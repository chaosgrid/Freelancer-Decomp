<script lang="ts">
  import type { GuideMermaidAnchor } from '../lib/types';
  import type { Theme } from '../lib/theme';
  import { fileHref, symbolHref } from '../lib/router';

  let {
    code,
    anchors,
    theme,
  }: {
    code: string;
    anchors: Record<string, GuideMermaidAnchor>;
    theme: Theme;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let errorMsg = $state<string | null>(null);
  let seq = 0;

  async function renderDiagram() {
    if (!containerEl) return;
    errorMsg = null;
    try {
      const { default: mermaid } = await import('mermaid');
      mermaid.initialize({
        startOnLoad: false,
        securityLevel: 'loose',
        theme: theme === 'dark' ? 'dark' : 'default',
        fontFamily: 'ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
      });
      seq += 1;
      const renderId = `mmd-${seq}-${Math.random().toString(36).slice(2, 7)}`;
      const { svg } = await mermaid.render(renderId, code);
      containerEl.innerHTML = svg;

      // Bind clickable links onto anchored Mermaid nodes
      const svgEl = containerEl.querySelector('svg');
      if (svgEl) {
        for (const [nodeId, anchor] of Object.entries(anchors)) {
          const href = anchor.kind === 'symbol' ? symbolHref(anchor.target) : fileHref(anchor.target);
          // Mermaid flowchart nodes have id like "flowchart-<nodeId>-<num>" or data-id="<nodeId>"
          const candidates = svgEl.querySelectorAll(
            `g.node[id^="flowchart-${CSS.escape(nodeId)}-"], g.node[data-id="${CSS.escape(nodeId)}"], g[id="${CSS.escape(nodeId)}"]`
          );
          candidates.forEach((el) => {
            const g = el as SVGGElement;
            g.style.cursor = 'pointer';
            g.classList.add('mmd-anchored-node');
            const titleEl = document.createElementNS('http://www.w3.org/2000/svg', 'title');
            titleEl.textContent = `${anchor.name} (${anchor.module || anchor.kind}) — click to open`;
            g.appendChild(titleEl);
            g.addEventListener('click', (e) => {
              e.preventDefault();
              window.location.hash = href;
            });
          });
        }
      }
    } catch (err) {
      errorMsg = err instanceof Error ? err.message : String(err);
    }
  }

  $effect(() => {
    void code;
    void anchors;
    void theme;
    renderDiagram();
  });
</script>

<div class="mmd-card card">
  {#if errorMsg}
    <div class="notice-banner">Diagram render error: {errorMsg}</div>
  {/if}
  <div class="mmd-canvas" bind:this={containerEl}></div>
  {#if Object.keys(anchors).length > 0}
    <div class="mmd-anchors">
      <span class="faint">Linked nodes:</span>
      {#each Object.entries(anchors) as [nid, anc]}
        <a
          class="badge badge-neutral mono"
          href={anc.kind === 'symbol' ? symbolHref(anc.target) : fileHref(anc.target)}
        >
          {anc.name}
        </a>
      {/each}
    </div>
  {/if}
</div>

<style>
  .mmd-card {
    margin: 1rem 0;
    overflow: hidden;
  }
  .mmd-canvas {
    padding: 1rem;
    overflow-x: auto;
    background: var(--graph-bg);
    text-align: center;
  }
  .mmd-canvas :global(svg) {
    max-width: 100%;
    height: auto;
  }
  .mmd-canvas :global(.mmd-anchored-node:hover rect),
  .mmd-canvas :global(.mmd-anchored-node:hover polygon) {
    stroke: var(--accent) !important;
    stroke-width: 2.5px !important;
  }
  .mmd-anchors {
    padding: 0.5rem 0.85rem;
    border-top: 1px solid var(--border);
    background: var(--bg-muted);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.4rem;
    font-size: 0.78rem;
  }
</style>
