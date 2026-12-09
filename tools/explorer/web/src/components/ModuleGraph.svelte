<script lang="ts">
  import { onMount, onDestroy, untrack } from 'svelte';
  import cytoscape, { type Core, type ElementDefinition } from 'cytoscape';
  import ELK, { type ElkNode, type ElkPoint } from 'elkjs/lib/elk.bundled.js';
  import type { GroupInfo, OverviewModule, ProcessInfo } from '../lib/types';
  import { attachMiddleButtonPan } from '../lib/graph-pan';
  import { themeSize, themeVar, type Theme } from '../lib/theme';

  const elkEngine = new ELK();

  type CollapsedSet = 'resources' | 'third_party' | 'plugins';

  let {
    modules,
    groups,
    activeProcess,
    collapseResources,
    collapseThirdParty,
    collapsePlugins,
    hideImpliedEdges,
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
    collapsePlugins: boolean;
    hideImpliedEdges: boolean;
    edgeMode: 'build' | 'runtime' | 'all';
    selectedModule: string | null;
    selectedEdge: { source: string; target: string } | null;
    theme: Theme;
    onSelectModule: (name: string | null) => void;
    onSelectEdge: (edge: { source: string; target: string } | null) => void;
    onExpandCollapsed: (which: CollapsedSet) => void;
    onOpenModule: (name: string) => void;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let cy: Core | null = null;
  let renderSeq = 0;

  // The layout stacks the modules in bands by role, from the executables at the top down to the
  // foundation everything links against; inside the bands ELK layers them by dependency.
  const BANDS = [
    'Executables',
    'Network & RPC',
    'Game core & resources',
    'Engine & media',
    'Foundation',
  ];
  const GROUP_BAND: Record<string, number> = {
    executables: 0,
    network: 1,
    game: 2,
    resources: 2,
    engine_core: 3,
    engine_render: 3,
    third_party: 4,
  };

  // Proxy nodes that stand for a collapsed set of modules.
  const PROXY: Record<CollapsedSet, { id: string; band: number; label: (n: number) => string }> = {
    resources: { id: '__group_resources__', band: 2, label: (n) => `Resource DLLs (${n})` },
    third_party: { id: '__group_third_party__', band: 4, label: (n) => `Third-party (${n})` },
    plugins: { id: '__group_plugins__', band: 3, label: (n) => `DACOM plugins (${n})` },
  };
  const PROXY_IDS = new Set(Object.values(PROXY).map((p) => p.id));

  // Module names are shown at the small interface text size, never below 11 px on screen.
  const MIN_LABEL_PX = 11;
  const MAX_INITIAL_ZOOM = 1.15;
  const PANEL_MIN_HEIGHT = 380;
  const PANEL_MAX_HEIGHT = 760;
  const VIEW_PAD = 24;
  const CONTROLS_HEIGHT = 48;

  interface GraphNode {
    id: string;
    label: string;
    band: number;
    kind: string;
    isThirdParty: boolean;
    isResource: boolean;
    collapsed: boolean;
  }

  interface GraphEdge {
    source: string;
    target: string;
    styleKind: 'build' | 'runtime' | 'symbol';
  }

  function isBuildDep(kinds: string[]): boolean {
    return kinds.includes('projectRef') || kinds.includes('link');
  }

  /** Drops build edges that a longer build path already implies (transitive reduction). */
  function withoutImpliedEdges(edges: GraphEdge[]): GraphEdge[] {
    const out = new Map<string, string[]>();
    for (const e of edges) {
      if (e.styleKind !== 'build') continue;
      if (!out.has(e.source)) out.set(e.source, []);
      out.get(e.source)!.push(e.target);
    }
    // Whether `to` is reachable from `from` without using the direct edge from -> to.
    const reachableAvoidingDirect = (from: string, to: string): boolean => {
      const seen = new Set<string>([from]);
      const stack = (out.get(from) ?? []).filter((n) => n !== to);
      while (stack.length > 0) {
        const n = stack.pop()!;
        if (n === to) return true;
        if (seen.has(n)) continue;
        seen.add(n);
        stack.push(...(out.get(n) ?? []));
      }
      return false;
    };
    return edges.filter((e) => e.styleKind !== 'build' || !reachableAvoidingDirect(e.source, e.target));
  }

  function buildGraph(): { nodes: GraphNode[]; edges: GraphEdge[] } {
    const allowedSet = activeProcess
      ? new Set([
          ...activeProcess.linkedModules,
          ...activeProcess.dacomLibraries,
          ...activeProcess.runtimeLoadedModules,
          ...activeProcess.staticLibraries,
        ])
      : null;
    const visibleModules = modules.filter((m) => !allowedSet || allowedSet.has(m.name));
    const visibleNames = new Set(visibleModules.map((m) => m.name));

    // DACOM plugins: engine and media DLLs that no module links against and that link nothing
    // but dacom; the executables load them at run time through DACOM.
    const linkedAgainst = new Set<string>();
    for (const m of visibleModules) {
      for (const dep of m.dependencies) {
        if (visibleNames.has(dep.target) && isBuildDep(dep.kinds)) linkedAgainst.add(dep.target);
      }
    }
    const isPlugin = (m: OverviewModule) =>
      (m.group === 'engine_core' || m.group === 'engine_render') &&
      m.kind === 'dll' &&
      !linkedAgainst.has(m.name) &&
      m.dependencies.some((d) => d.target === 'dacom' && isBuildDep(d.kinds)) &&
      m.dependencies.every((d) => !isBuildDep(d.kinds) || d.target === 'dacom');

    const members: Record<CollapsedSet, OverviewModule[]> = {
      resources: collapseResources ? visibleModules.filter((m) => m.isResource) : [],
      third_party: collapseThirdParty ? visibleModules.filter((m) => m.isThirdParty) : [],
      plugins: collapsePlugins ? visibleModules.filter(isPlugin) : [],
    };
    const redirect = new Map<string, string>();
    for (const set of Object.keys(members) as CollapsedSet[]) {
      for (const m of members[set]) redirect.set(m.name, PROXY[set].id);
    }

    const nodes: GraphNode[] = [];
    for (const m of visibleModules) {
      if (redirect.has(m.name)) continue;
      nodes.push({
        id: m.name,
        label: m.name,
        band: GROUP_BAND[m.group] ?? 3,
        kind: m.kind,
        isThirdParty: m.isThirdParty,
        isResource: m.isResource,
        collapsed: false,
      });
    }
    for (const set of Object.keys(members) as CollapsedSet[]) {
      if (members[set].length === 0) continue;
      nodes.push({
        id: PROXY[set].id,
        label: PROXY[set].label(members[set].length),
        band: PROXY[set].band,
        kind: set,
        isThirdParty: set === 'third_party',
        isResource: set === 'resources',
        collapsed: true,
      });
    }
    const nodeIds = new Set(nodes.map((n) => n.id));

    const edgeMap = new Map<string, GraphEdge>();
    for (const m of visibleModules) {
      const src = redirect.get(m.name) ?? m.name;
      if (!nodeIds.has(src)) continue;
      for (const dep of m.dependencies) {
        const dst = redirect.get(dep.target) ?? dep.target;
        if (!nodeIds.has(dst) || src === dst) continue;
        const hasBuild = isBuildDep(dep.kinds);
        const hasRuntime = dep.kinds.includes('runtimeLoad');
        const hasSymbol = dep.kinds.includes('symbolRef');
        if (edgeMode === 'build' && !hasBuild) continue;
        if (edgeMode === 'runtime' && !hasBuild && !hasRuntime) continue;
        if (edgeMode === 'all' && !hasBuild && !hasRuntime && !hasSymbol) continue;
        const styleKind = hasBuild ? 'build' : hasRuntime ? 'runtime' : 'symbol';
        const key = `${src}->${dst}`;
        const prev = edgeMap.get(key);
        if (!prev || (styleKind === 'build' && prev.styleKind !== 'build')) {
          edgeMap.set(key, { source: src, target: dst, styleKind });
        }
      }
    }
    let edges = [...edgeMap.values()];
    if (hideImpliedEdges) edges = withoutImpliedEdges(edges);

    // The module everything else rests on (dacom) and other engine modules that only others
    // depend on sit in the foundation band with the third-party libraries.
    const hasOut = new Set(edges.map((e) => e.source));
    const hasIn = new Set(edges.map((e) => e.target));
    for (const n of nodes) {
      const mod = visibleModules.find((m) => m.name === n.id);
      if (mod?.group === 'engine_core' && !hasOut.has(n.id) && hasIn.has(n.id)) n.band = 4;
    }

    // A fixed input order keeps the layout the same on every load.
    const groupOrder = (id: string) => {
      const mod = visibleModules.find((m) => m.name === id);
      return mod ? (groups[mod.group]?.order ?? 99) : 99;
    };
    nodes.sort(
      (a, b) =>
        a.band - b.band ||
        Number(a.collapsed) - Number(b.collapsed) ||
        groupOrder(a.id) - groupOrder(b.id) ||
        a.id.localeCompare(b.id)
    );
    edges.sort((a, b) => `${a.source}->${a.target}`.localeCompare(`${b.source}->${b.target}`));
    return { nodes, edges };
  }

  function buildElements(graph: { nodes: GraphNode[]; edges: GraphEdge[] }): ElementDefinition[] {
    const elements: ElementDefinition[] = graph.nodes.map((n) => ({
      data: {
        id: n.id,
        label: n.label,
        band: n.band,
        kind: n.kind,
        isThirdParty: n.isThirdParty,
        isResource: n.isResource,
        collapsed: n.collapsed,
      },
    }));
    for (const e of graph.edges) {
      elements.push({
        data: { id: `${e.source}->${e.target}`, source: e.source, target: e.target, styleKind: e.styleKind },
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
          'font-size': themeSize('--fs-xs', 12),
          'font-family': mono,
          'text-valign': 'center',
          'text-halign': 'center',
          width: 'label',
          height: 28,
          padding: '9px',
          shape: 'rectangle',
          'background-color': c('node', '#0d1626'),
          'border-width': 1.5,
          'border-color': c('dll', '#5cc8ff'),
          color: c('node-text', '#dbe7f5'),
          'z-index': 10,
          'z-index-compare': 'manual',
          'transition-property': 'opacity',
          'transition-duration': 120,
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
        selector: 'node[kind = "lib"], node[kind = "third_party"], node[?isThirdParty]',
        style: {
          'background-color': c('lib-bg', '#1c1a33'),
          'border-color': c('lib', '#b69cff'),
          'border-style': 'dashed',
        },
      },
      {
        selector: 'node[kind = "resources"], node[?isResource]',
        style: {
          'background-color': c('res-bg', '#0d1626'),
          'border-color': c('res', '#6f86a3'),
        },
      },
      {
        selector: 'node[?collapsed]',
        style: {
          'border-style': 'dashed',
          color: c('group-text', '#8ea3bd'),
        },
      },
      {
        selector: 'node[?isBand]',
        style: {
          label: '',
          width: 'data(w)',
          height: 'data(h)',
          padding: '0px',
          'background-color': c('group-bg', '#0a1322'),
          'background-opacity': 0.55,
          'border-width': 1,
          'border-color': c('group-border', '#1d3350'),
          events: 'no',
          'z-index': 0,
        },
      },
      {
        selector: 'node[?isBandLabel]',
        style: {
          width: 1,
          height: 1,
          padding: '0px',
          'background-opacity': 0,
          'border-width': 0,
          'text-halign': 'right',
          'text-valign': 'center',
          'font-family': display,
          'font-size': themeSize('--fs-label', 12),
          'font-weight': 'bold',
          'text-transform': 'uppercase',
          color: c('group-text', '#8ea3bd'),
          events: 'no',
          'z-index': 1,
        },
      },
      {
        // The border width stays as it is: the edge routes end on the node outline of the
        // layout, and Cytoscape does not draw an edge whose first route point lies inside
        // a node that has grown. The glow is an underlay, which is not part of the outline.
        selector: 'node:selected, node.active-mod',
        style: {
          'border-color': c('select', '#a8e2ff'),
          'background-color': c('select-bg', '#123a55'),
          'underlay-color': c('select', '#a8e2ff'),
          'underlay-padding': 4,
          'underlay-opacity': 0.28,
        },
      },
      {
        selector: 'edge',
        style: {
          width: 1.5,
          'line-color': c('edge', '#3a5577'),
          'target-arrow-color': c('edge', '#3a5577'),
          'target-arrow-shape': 'triangle',
          'arrow-scale': 0.9,
          'curve-style': 'bezier',
          opacity: 0.9,
          'z-index': 5,
          'z-index-compare': 'manual',
        },
      },
      {
        // Routed by ELK: the edge starts and ends at the route's own end points on the node
        // outlines, so the arrowhead sits on the line and touches the node.
        selector: 'edge[srcEnd]',
        style: {
          'curve-style': 'straight',
          'source-endpoint': 'data(srcEnd)',
          'target-endpoint': 'data(tgtEnd)',
        },
      },
      {
        // The bend points as segments relative to the line between the node centres.
        selector: 'edge[segW]',
        style: {
          'curve-style': 'segments',
          'segment-weights': 'data(segW)',
          'segment-distances': 'data(segD)',
          'edge-distances': 'node-position',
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
          opacity: 0.2,
        },
      },
    ] as cytoscape.StylesheetStyle[];
  }

  function isCollapsedProxyId(id: string): boolean {
    return PROXY_IDS.has(id);
  }

  function proxySet(id: string): CollapsedSet | null {
    for (const set of Object.keys(PROXY) as CollapsedSet[]) {
      if (PROXY[set].id === id) return set;
    }
    return null;
  }

  /** Background boxes and labels of the bands, from the laid-out module positions. */
  function addBands(core: Core) {
    const mods = core.nodes();
    if (mods.length === 0) return;
    const all = mods.boundingBox({ includeLabels: true });
    // A gutter on the left keeps the band labels clear of the modules and their links.
    const x1 = all.x1 - 124;
    const x2 = all.x2 + 20;
    const ranges: { band: number; y1: number; y2: number }[] = [];
    for (let band = 0; band < BANDS.length; band += 1) {
      const inBand = mods.filter((n) => n.data('band') === band);
      if (inBand.length === 0) continue;
      const bb = inBand.boundingBox({ includeLabels: true });
      ranges.push({ band, y1: bb.y1, y2: bb.y2 });
    }
    // Neighbouring bands meet halfway between their modules.
    const elements: ElementDefinition[] = [];
    ranges.forEach((r, i) => {
      const top = i === 0 ? r.y1 - 26 : (ranges[i - 1].y2 + r.y1) / 2;
      const bottom = i === ranges.length - 1 ? r.y2 + 12 : (r.y2 + ranges[i + 1].y1) / 2;
      elements.push({
        data: { id: `band:${r.band}`, isBand: true, w: x2 - x1, h: bottom - top - 4 },
        position: { x: (x1 + x2) / 2, y: (top + bottom) / 2 },
        locked: true,
        selectable: false,
        grabbable: false,
      });
      elements.push({
        data: { id: `band-label:${r.band}`, isBandLabel: true, label: BANDS[r.band] },
        position: { x: x1 + 8, y: top + 11 },
        locked: true,
        selectable: false,
        grabbable: false,
      });
    });
    core.add(elements);
  }

  /**
   * Initial view: the whole graph when its names stay readable, otherwise the readable zoom
   * from the top of the graph (the executables), to be panned from there. The panel grows with
   * the graph up to a limit.
   */
  function initialView(core: Core) {
    if (!containerEl) return;
    const fontPx = themeSize('--fs-xs', 12);
    const readableZoom = MIN_LABEL_PX / fontPx;
    const bb = core.elements().boundingBox();
    const wanted = bb.h * readableZoom + 2 * VIEW_PAD + CONTROLS_HEIGHT;
    const height = Math.round(Math.max(PANEL_MIN_HEIGHT, Math.min(PANEL_MAX_HEIGHT, wanted)));
    containerEl.style.height = `${height}px`;
    core.resize();
    const w = core.width();
    const h = core.height() - CONTROLS_HEIGHT;
    let zoom = Math.min((w - 2 * VIEW_PAD) / bb.w, (h - 2 * VIEW_PAD) / bb.h, MAX_INITIAL_ZOOM);
    let panY = VIEW_PAD + (h - 2 * VIEW_PAD - bb.h * zoom) / 2 - bb.y1 * zoom;
    if (zoom < readableZoom) {
      zoom = readableZoom;
      panY = VIEW_PAD - bb.y1 * zoom;
    }
    let panX = w / 2 - (bb.x1 + bb.w / 2) * zoom;
    if (bb.w * zoom > w - 2 * VIEW_PAD) {
      // Wider than the panel: start at the executables.
      const exes = core.nodes('[kind = "exe"]');
      const anchor = exes.length > 0 ? exes.boundingBox() : bb;
      panX = w / 2 - (anchor.x1 + anchor.w / 2) * zoom;
      panX = Math.min(VIEW_PAD - bb.x1 * zoom, Math.max(w - VIEW_PAD - bb.x2 * zoom, panX));
    }
    core.viewport({ zoom, pan: { x: panX, y: panY } });
  }

  function renderGraph() {
    if (!containerEl) return;
    const seq = ++renderSeq;
    if (cy) {
      cy.destroy();
      cy = null;
    }
    const graph = buildGraph();
    const core = cytoscape({
      container: containerEl,
      elements: buildElements(graph),
      style: makeStyle(theme),
      userZoomingEnabled: false,
      minZoom: 0.15,
      maxZoom: 3.5,
    });
    cy = core;

    core.on('tap', 'node', (evt) => {
      const node = evt.target;
      if (node.data('isBand') || node.data('isBandLabel')) return;
      const set = proxySet(node.id());
      if (set) {
        onExpandCollapsed(set);
        return;
      }
      onSelectEdge(null);
      onSelectModule(node.id());
    });

    core.on('dbltap', 'node', (evt) => {
      const node = evt.target;
      if (node.data('isBand') || node.data('isBandLabel') || node.data('collapsed')) return;
      onOpenModule(node.id());
    });

    core.on('tap', 'edge', (evt) => {
      const edge = evt.target;
      const source = edge.data('source') as string;
      const target = edge.data('target') as string;
      if (isCollapsedProxyId(source) || isCollapsedProxyId(target)) return;
      onSelectModule(null);
      onSelectEdge({ source, target });
    });

    core.on('tap', (evt) => {
      if (evt.target === core) {
        onSelectModule(null);
        onSelectEdge(null);
      }
    });

    // Hovering a module emphasises it and its direct neighbours, as a selection does.
    core.on('mouseover', 'node', (evt) => {
      const node = evt.target;
      if (node.data('isBand') || node.data('isBandLabel')) return;
      if (containerEl) containerEl.style.cursor = 'pointer';
      if (!node.data('collapsed')) applySelectionHighlight(node.id(), null);
    });

    core.on('mouseover', 'edge', (evt) => {
      const source = evt.target.data('source') as string;
      const target = evt.target.data('target') as string;
      if (containerEl && !isCollapsedProxyId(source) && !isCollapsedProxyId(target)) {
        containerEl.style.cursor = 'pointer';
      }
    });

    core.on('mouseout', 'node, edge', () => {
      if (containerEl) containerEl.style.cursor = '';
      applySelectionHighlight(selectedModule, selectedEdge);
    });

    const elkGraph: ElkNode = {
      id: 'root',
      layoutOptions: {
        'elk.algorithm': 'layered',
        'elk.direction': 'DOWN',
        'elk.partitioning.activate': 'true',
        'elk.edgeRouting': 'ORTHOGONAL',
        'elk.spacing.nodeNode': '22',
        'elk.spacing.edgeNode': '14',
        'elk.spacing.edgeEdge': '8',
        'elk.layered.spacing.nodeNodeBetweenLayers': '44',
        'elk.layered.spacing.edgeNodeBetweenLayers': '14',
        'elk.layered.spacing.edgeEdgeBetweenLayers': '8',
        'elk.layered.crossingMinimization.strategy': 'LAYER_SWEEP',
        'elk.layered.nodePlacement.strategy': 'BRANDES_KOEPF',
        'elk.layered.nodePlacement.bk.fixedAlignment': 'BALANCED',
        'elk.separateConnectedComponents': 'false',
        'elk.randomSeed': '1',
      },
      children: core.nodes().map((n) => ({
        id: n.id(),
        width: n.outerWidth(),
        height: n.outerHeight(),
        layoutOptions: { 'elk.partitioning.partition': String(n.data('band')) },
      })),
      edges: core.edges().map((e) => ({ id: e.id(), sources: [e.source().id()], targets: [e.target().id()] })),
    };
    elkEngine
      .layout(elkGraph)
      .then((result) => {
        if (seq !== renderSeq || cy !== core) return;
        core.batch(() => {
          for (const child of result.children ?? []) {
            core.getElementById(child.id).position({
              x: (child.x ?? 0) + (child.width ?? 0) / 2,
              y: (child.y ?? 0) + (child.height ?? 0) / 2,
            });
          }
          for (const edge of result.edges ?? []) {
            const section = edge.sections?.[0];
            if (!section) continue;
            const ele = core.getElementById(edge.id);
            const src = ele.source().position();
            const tgt = ele.target().position();
            const offset = (p: ElkPoint, node: { x: number; y: number }) =>
              `${(p.x - node.x).toFixed(2)}px ${(p.y - node.y).toFixed(2)}px`;
            ele.data({ srcEnd: offset(section.startPoint, src), tgtEnd: offset(section.endPoint, tgt) });
            const bends = section.bendPoints ?? [];
            const route = bends.length > 0 ? routeAsSegments(src, tgt, bends) : null;
            if (route) ele.data({ segW: route.weights, segD: route.distances });
          }
        });
        addBands(core);
        initialView(core);
        untrack(() => applySelectionHighlight(selectedModule, selectedEdge));
      })
      .catch((err: unknown) => {
        console.error('Module graph layout failed', err);
      });
  }

  /**
   * Cytoscape segment weights and distances for route points: the share along the line from
   * the source centre to the target centre, and the signed distance from that line.
   */
  function routeAsSegments(
    src: { x: number; y: number },
    tgt: { x: number; y: number },
    points: ElkPoint[]
  ): { weights: string; distances: string } | null {
    const dx = tgt.x - src.x;
    const dy = tgt.y - src.y;
    const lengthSq = dx * dx + dy * dy;
    if (lengthSq < 1) return null;
    const length = Math.sqrt(lengthSq);
    const nx = -dy / length;
    const ny = dx / length;
    const weights: string[] = [];
    const distances: string[] = [];
    for (const p of points) {
      const px = p.x - src.x;
      const py = p.y - src.y;
      weights.push(((px * dx + py * dy) / lengthSq).toFixed(4));
      distances.push((px * nx + py * ny).toFixed(2));
    }
    return { weights: weights.join(' '), distances: distances.join(' ') };
  }

  function applySelectionHighlight(
    sel: string | null,
    edgeSel: { source: string; target: string } | null
  ) {
    if (!cy) return;
    const graphEls = cy.elements().not('[?isBand]').not('[?isBandLabel]');
    graphEls.removeClass('active-mod active-edge highlighted-out highlighted-in dimmed');
    if (sel) {
      const node = cy.getElementById(sel);
      if (!node || node.length === 0) return;
      const outEdges = node.outgoers('edge');
      const inEdges = node.incomers('edge');
      const neighbors = outEdges.targets().union(inEdges.sources());
      graphEls.not(node).not(neighbors).not(outEdges).not(inEdges).addClass('dimmed');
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
      graphEls.not(edge).not(srcNode).not(dstNode).addClass('dimmed');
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
    cy?.fit(undefined, VIEW_PAD);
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
    void collapsePlugins;
    void hideImpliedEdges;
    void edgeMode;
    void theme;
    renderGraph();
  });

  $effect(() => {
    applySelectionHighlight(selectedModule, selectedEdge);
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
