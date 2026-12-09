<script lang="ts">
  import { onMount, onDestroy, untrack } from 'svelte';
  import cytoscape, { type Core, type ElementDefinition } from 'cytoscape';
  import elk from 'cytoscape-elk';
  import type { GroupInfo, OverviewModule, ProcessInfo } from '../lib/types';
  import { themeSize, themeVar, type Theme } from '../lib/theme';

  cytoscape.use(elk);

  let {
    modules,
    groups,
    activeProcess,
    collapseResources,
    collapseThirdParty,
    edgeMode,
    selectedModule,
    selectedEdge,
    theme,
    onSelectModule,
    onSelectEdge,
    onExpandCollapsed,
    onOpenModule,
  }: {
    modules: OverviewModule[];
    groups: Record<string, GroupInfo>;
    activeProcess: ProcessInfo | null;
    collapseResources: boolean;
    collapseThirdParty: boolean;
    edgeMode: 'build' | 'runtime' | 'all';
    selectedModule: string | null;
    selectedEdge: { source: string; target: string } | null;
    theme: Theme;
    onSelectModule: (name: string | null) => void;
    onSelectEdge: (edge: { source: string; target: string } | null) => void;
    onExpandCollapsed: (which: 'resources' | 'third_party') => void;
    onOpenModule: (name: string) => void;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let cy: Core | null = null;

  function buildElements(): ElementDefinition[] {
    const allowedSet = activeProcess
      ? new Set([
          ...activeProcess.linkedModules,
          ...activeProcess.dacomLibraries,
          ...activeProcess.runtimeLoadedModules,
          ...activeProcess.staticLibraries,
        ])
      : null;

    const visibleModules = modules.filter((m) => !allowedSet || allowedSet.has(m.name));
    const resourceMods = visibleModules.filter((m) => m.isResource);
    const tpMods = visibleModules.filter((m) => m.isThirdParty);

    const elements: ElementDefinition[] = [];
    const usedGroups = new Set<string>();
    const nodeIds = new Set<string>();

    // Map collapsed module names to their proxy node id
    const targetRedirect = new Map<string, string>();
    if (collapseResources && resourceMods.length > 0) {
      for (const m of resourceMods) targetRedirect.set(m.name, '__group_resources__');
    }
    if (collapseThirdParty && tpMods.length > 0) {
      for (const m of tpMods) targetRedirect.set(m.name, '__group_third_party__');
    }

    for (const m of visibleModules) {
      if (targetRedirect.has(m.name)) continue;
      usedGroups.add(m.group);
      nodeIds.add(m.name);
      elements.push({
        data: {
          id: m.name,
          label: m.name,
          parent: `grp:${m.group}`,
          kind: m.kind,
          isThirdParty: m.isThirdParty,
          isResource: m.isResource,
          collapsed: false,
        },
      });
    }

    if (collapseResources && resourceMods.length > 0) {
      usedGroups.add('resources');
      nodeIds.add('__group_resources__');
      elements.push({
        data: {
          id: '__group_resources__',
          label: `Resource DLLs (${resourceMods.length}) — click to expand`,
          parent: 'grp:resources',
          kind: 'res-group',
          collapsed: true,
        },
      });
    }

    if (collapseThirdParty && tpMods.length > 0) {
      usedGroups.add('third_party');
      nodeIds.add('__group_third_party__');
      elements.push({
        data: {
          id: '__group_third_party__',
          label: `Third-Party (${tpMods.length}) — click to expand`,
          parent: 'grp:third_party',
          kind: 'tp-group',
          collapsed: true,
        },
      });
    }

    for (const grpKey of usedGroups) {
      elements.push({
        data: {
          id: `grp:${grpKey}`,
          label: groups[grpKey]?.label ?? grpKey,
          isGroup: true,
        },
      });
    }

    const edgeSet = new Map<string, { source: string; target: string; styleKind: string }>();
    for (const m of visibleModules) {
      const src = targetRedirect.get(m.name) ?? m.name;
      if (!nodeIds.has(src)) continue;
      for (const dep of m.dependencies) {
        const dst = targetRedirect.get(dep.target) ?? dep.target;
        if (!nodeIds.has(dst) || src === dst) continue;
        const hasBuild = dep.kinds.includes('projectRef') || dep.kinds.includes('link');
        const hasRuntime = dep.kinds.includes('runtimeLoad');
        const hasSymbol = dep.kinds.includes('symbolRef');

        if (edgeMode === 'build' && !hasBuild) continue;
        if (edgeMode === 'runtime' && !hasBuild && !hasRuntime) continue;
        if (edgeMode === 'all' && !hasBuild && !hasRuntime && !hasSymbol) continue;

        const styleKind = hasBuild ? 'build' : hasRuntime ? 'runtime' : 'symbol';
        const eKey = `${src}->${dst}`;
        const prev = edgeSet.get(eKey);
        if (!prev || (styleKind === 'build' && prev.styleKind !== 'build')) {
          edgeSet.set(eKey, { source: src, target: dst, styleKind });
        }
      }
    }

    for (const [eKey, e] of edgeSet.entries()) {
      elements.push({
        data: {
          id: eKey,
          source: e.source,
          target: e.target,
          styleKind: e.styleKind,
        },
      });
    }

    return elements;
  }

  // Colours come from the --graph-* theme variables; `theme` is passed so the graph re-renders on
  // a switch.
  function makeStyle(t: Theme) {
    void t;
    const c = (name: string, fallback: string) => themeVar(`--graph-${name}`, fallback);
    const display = themeVar('--font-display', 'sans-serif');
    const mono = themeVar('--font-mono', 'monospace');
    return [
      {
        selector: 'node',
        style: {
          label: 'data(label)',
          'font-size': themeSize('--fs-2xs', 11),
          'font-family': mono,
          'text-valign': 'center',
          'text-halign': 'center',
          width: 'label',
          height: 28,
          padding: '8px',
          shape: 'rectangle',
          'background-color': c('node', '#0d1626'),
          'border-width': 1.5,
          'border-color': c('dll', '#5cc8ff'),
          color: c('node-text', '#dbe7f5'),
        },
      },
      {
        selector: 'node[kind = "exe"]',
        style: {
          'background-color': c('exe-bg', '#2a2214'),
          'border-color': c('exe', '#ffb347'),
          'border-width': 2,
          'font-weight': 'bold',
        },
      },
      {
        selector: 'node[kind = "lib"], node[kind = "tp-group"], node[?isThirdParty]',
        style: {
          'background-color': c('lib-bg', '#1c1a33'),
          'border-color': c('lib', '#b69cff'),
          'border-style': 'dashed',
        },
      },
      {
        selector: 'node[kind = "res-group"], node[?isResource]',
        style: {
          'background-color': c('res-bg', '#0d1626'),
          'border-color': c('res', '#6f86a3'),
        },
      },
      {
        selector: 'node[?isGroup]',
        style: {
          'text-valign': 'top',
          'text-halign': 'center',
          'text-margin-y': -6,
          'font-family': display,
          'font-size': themeSize('--fs-xs', 12),
          'font-weight': 'bold',
          'text-transform': 'uppercase',
          'background-color': c('group-bg', '#0a1322'),
          'background-opacity': 0.6,
          'border-width': 1,
          'border-color': c('group-border', '#1d3350'),
          color: c('group-text', '#8ea3bd'),
          padding: '14px',
        },
      },
      {
        selector: 'node:selected, node.active-mod',
        style: {
          'border-width': 3,
          'border-color': c('select', '#a8e2ff'),
          'background-color': c('select-bg', '#123a55'),
        },
      },
      {
        selector: 'edge',
        style: {
          width: 1.4,
          'line-color': c('edge', '#3a5577'),
          'target-arrow-color': c('edge', '#3a5577'),
          'target-arrow-shape': 'triangle',
          'arrow-scale': 0.8,
          'curve-style': 'bezier',
          opacity: 0.85,
        },
      },
      {
        selector: 'edge[styleKind = "runtime"]',
        style: {
          'line-style': 'dashed',
          'line-color': c('edge-runtime', '#2b8fd0'),
          'target-arrow-color': c('edge-runtime', '#2b8fd0'),
        },
      },
      {
        selector: 'edge[styleKind = "symbol"]',
        style: {
          'line-style': 'dotted',
          'line-color': c('edge-symbol', '#8f7bd6'),
          'target-arrow-color': c('edge-symbol', '#8f7bd6'),
          opacity: 0.6,
        },
      },
      {
        selector: 'edge.highlighted-out',
        style: {
          width: 2.6,
          'line-color': c('edge-out', '#5cc8ff'),
          'target-arrow-color': c('edge-out', '#5cc8ff'),
          opacity: 1,
          'z-index': 20,
        },
      },
      {
        selector: 'edge.highlighted-in',
        style: {
          width: 2.6,
          'line-color': c('edge-in', '#ffb347'),
          'target-arrow-color': c('edge-in', '#ffb347'),
          opacity: 1,
          'z-index': 20,
        },
      },
      {
        selector: 'edge.active-edge',
        style: {
          width: 3,
          'line-color': c('edge-active', '#a8e2ff'),
          'target-arrow-color': c('edge-active', '#a8e2ff'),
          opacity: 1,
          'z-index': 25,
        },
      },
      {
        selector: '.dimmed',
        style: {
          opacity: 0.18,
        },
      },
    ] as cytoscape.StylesheetStyle[];
  }

  function isCollapsedProxyId(id: string): boolean {
    return id === '__group_resources__' || id === '__group_third_party__';
  }

  function renderGraph() {
    if (!containerEl) return;
    if (cy) {
      cy.destroy();
      cy = null;
    }
    const elements = buildElements();
    cy = cytoscape({
      container: containerEl,
      elements,
      style: makeStyle(theme),
      userZoomingEnabled: false,
      minZoom: 0.15,
      maxZoom: 3.5,
    });

    cy.on('tap', 'node', (evt) => {
      const node = evt.target;
      if (node.data('isGroup')) return;
      const id = node.id();
      if (id === '__group_resources__') {
        onExpandCollapsed('resources');
        return;
      }
      if (id === '__group_third_party__') {
        onExpandCollapsed('third_party');
        return;
      }
      if (node.data('collapsed')) return;
      onSelectEdge(null);
      onSelectModule(id);
    });

    cy.on('dbltap', 'node', (evt) => {
      const node = evt.target;
      if (node.data('isGroup') || node.data('collapsed')) return;
      onOpenModule(node.id());
    });

    cy.on('tap', 'edge', (evt) => {
      const edge = evt.target;
      const source = edge.data('source') as string;
      const target = edge.data('target') as string;
      if (isCollapsedProxyId(source) || isCollapsedProxyId(target)) return;
      onSelectModule(null);
      onSelectEdge({ source, target });
    });

    cy.on('tap', (evt) => {
      if (evt.target === cy) {
        onSelectModule(null);
        onSelectEdge(null);
      }
    });

    cy.on('mouseover', 'node', (evt) => {
      if (containerEl && !evt.target.data('isGroup')) {
        containerEl.style.cursor = 'pointer';
      }
    });

    cy.on('mouseover', 'edge', (evt) => {
      const source = evt.target.data('source') as string;
      const target = evt.target.data('target') as string;
      if (containerEl && !isCollapsedProxyId(source) && !isCollapsedProxyId(target)) {
        containerEl.style.cursor = 'pointer';
      }
    });

    cy.on('mouseout', 'node, edge', () => {
      if (containerEl) containerEl.style.cursor = '';
    });

    const layout = cy.layout({
      name: 'elk',
      fit: true,
      padding: 24,
      elk: {
        algorithm: 'layered',
        'elk.direction': 'DOWN',
        'elk.spacing.nodeNode': 24,
        'elk.layered.spacing.nodeNodeBetweenLayers': 42,
        'elk.hierarchyHandling': 'INCLUDE_CHILDREN',
      },
    } as cytoscape.LayoutOptions);
    layout.run();
    untrack(() => applySelectionHighlight(selectedModule, selectedEdge));
  }

  function applySelectionHighlight(
    sel: string | null,
    edgeSel: { source: string; target: string } | null
  ) {
    if (!cy) return;
    cy.elements().removeClass('active-mod active-edge highlighted-out highlighted-in dimmed');
    if (sel) {
      const node = cy.getElementById(sel);
      if (!node || node.length === 0) return;
      const outEdges = node.outgoers('edge');
      const inEdges = node.incomers('edge');
      const neighbors = outEdges.targets().union(inEdges.sources());
      cy.elements().not(node).not(neighbors).not(outEdges).not(inEdges).not('node[?isGroup]').addClass('dimmed');
      node.addClass('active-mod');
      outEdges.addClass('highlighted-out');
      inEdges.addClass('highlighted-in');
      return;
    }
    if (edgeSel) {
      const edge = cy.getElementById(`${edgeSel.source}->${edgeSel.target}`);
      if (!edge || edge.length === 0) return;
      const srcNode = cy.getElementById(edgeSel.source);
      const dstNode = cy.getElementById(edgeSel.target);
      cy.elements()
        .not(edge)
        .not(srcNode)
        .not(dstNode)
        .not('node[?isGroup]')
        .addClass('dimmed');
      srcNode.addClass('active-mod');
      dstNode.addClass('active-mod');
      edge.addClass('active-edge');
    }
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

  export function fitView() {
    cy?.fit(undefined, 24);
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
    // Re-render whenever inputs or theme change
    void modules;
    void activeProcess;
    void collapseResources;
    void collapseThirdParty;
    void edgeMode;
    void theme;
    renderGraph();
  });

  $effect(() => {
    applySelectionHighlight(selectedModule, selectedEdge);
  });

  let wheelTarget: HTMLDivElement | null = null;

  onMount(() => {
    if (containerEl) {
      wheelTarget = containerEl;
      wheelTarget.addEventListener('wheel', handleWheel, { passive: false });
    }
  });

  onDestroy(() => {
    wheelTarget?.removeEventListener('wheel', handleWheel);
    wheelTarget = null;
    cy?.destroy();
    cy = null;
  });
</script>

<div class="graph-shell">
  <div class="cy-box" bind:this={containerEl}></div>
  <div class="graph-controls">
    <button class="btn" onclick={() => zoomBy(1.35)} title="Zoom in">+</button>
    <button class="btn" onclick={() => zoomBy(1 / 1.35)} title="Zoom out">−</button>
    <button class="btn" onclick={fitView} title="Fit graph to view">Fit view</button>
    <span class="hint faint">Scroll to zoom · Click node or edge to inspect · Double-click node to open module</span>
  </div>
</div>

<style>
  .graph-shell {
    position: relative;
    background: var(--graph-bg);
  }
  .cy-box {
    width: 100%;
    height: 600px;
  }
  .graph-controls {
    position: absolute;
    left: 0.75rem;
    bottom: 0.75rem;
    right: 0.75rem;
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem 0.75rem;
    pointer-events: none;
    font-size: var(--fs-sm);
  }
  .graph-controls .btn {
    pointer-events: auto;
    min-width: 34px;
  }
  .hint {
    padding: 0.2rem 0.5rem;
    background: var(--bg-elev);
    border: 1px solid var(--border-soft);
  }
</style>
