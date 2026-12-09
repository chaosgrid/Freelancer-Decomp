<script lang="ts" module>
  let activeViewerToken: symbol | null = null;
</script>

<script lang="ts">
  import { tick } from 'svelte';
  import { loadFrameCapture } from '../lib/data';
  import {
    initialNavState,
    nextStageId,
    playTarget,
    playTick,
    previousStageId,
    scrubberValue,
    selectDraw as navSelectDraw,
    selectStage as navSelectStage,
    selectStageEnd,
    showView,
    stageDrawRange,
    startPlay,
    stepDraw as navStepDraw,
    stepStage as navStepStage,
    stopPlay,
    type FrameNavLayout,
    type FrameNavState,
    type FrameViewMode,
  } from '../lib/frame-nav';
  import { fileHref, symbolHref } from '../lib/router';
  import type { Theme } from '../lib/theme';
  import type {
    FrameCaptureData,
    FrameDraw,
    FrameEvent,
    FrameStage,
    GuideFrameBlock,
  } from '../lib/types';

  let {
    block,
    theme,
  }: {
    block: GuideFrameBlock;
    theme: Theme;
  } = $props();

  const viewerToken = Symbol('frame-viewer');

  let rootEl: HTMLElement | undefined = $state();
  let drawListEl: HTMLDivElement | undefined = $state();
  let maskCanvasEl: HTMLCanvasElement | undefined = $state();

  let data = $state<FrameCaptureData | null>(null);
  let loadError = $state<string | null>(null);

  // Selection, view and playback; the transitions are the functions of lib/frame-nav.ts.
  let nav = $state<FrameNavState>({ drawIdx: 0, stageId: null, mode: 'draw', playing: false });
  let showMask = $state(false);
  let showBbox = $state(false);
  let collapsedStages = $state<Record<string, boolean>>({});

  let selectedIdx = $derived(nav.drawIdx);
  let viewMode = $derived<FrameViewMode>(nav.mode);
  let playing = $derived(nav.playing);

  const preloadedUrls = new Set<string>();

  // Stage colours are the --stage-* theme variables in app.css.
  const STAGE_COLORS: Record<string, string> = {
    clear: 'var(--stage-clear)',
    background: 'var(--stage-background)',
    scene_opaque: 'var(--stage-opaque)',
    scene_alpha: 'var(--stage-alpha)',
    effects: 'var(--stage-effects)',
    hud: 'var(--stage-hud)',
    other: 'var(--stage-other)',
  };

  function stageColor(kind: string, index: number): string {
    if (kind in STAGE_COLORS) return STAGE_COLORS[kind];
    const palette = [
      'var(--stage-background)',
      'var(--stage-opaque)',
      'var(--stage-alpha)',
      'var(--stage-effects)',
      'var(--stage-hud)',
      'var(--stage-other)',
    ];
    return palette[index % palette.length];
  }

  function bundleAssetUrl(relAsset: string): string {
    const slash = block.src.lastIndexOf('/');
    const baseDir = slash >= 0 ? block.src.slice(0, slash + 1) : '';
    const full = `${baseDir}${relAsset}`
      .split('/')
      .filter((seg) => seg.length > 0)
      .map((seg) => encodeURIComponent(seg))
      .join('/');
    return `./data/guides/${full}`;
  }

  function parseCssColor(raw: string): [number, number, number] {
    const hex = /^#([0-9a-f]{6})$/i.exec(raw.trim());
    if (hex) {
      const n = parseInt(hex[1], 16);
      return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
    }
    const rgb = /^rgba?\(\s*(\d+)[,\s]+(\d+)[,\s]+(\d+)/i.exec(raw.trim());
    if (rgb) {
      return [Number(rgb[1]), Number(rgb[2]), Number(rgb[3])];
    }
    return [37, 99, 235];
  }

  $effect(() => {
    const src = block.src;
    const initStage = block.initialStage;
    data = null;
    loadError = null;
    nav = { drawIdx: 0, stageId: null, mode: 'draw', playing: false };
    collapsedStages = {};

    let cancelled = false;
    loadFrameCapture(src)
      .then((loaded) => {
        if (cancelled) return;
        data = loaded;
        nav = initialNavState(
          {
            drawStages: loaded.draws.map((d) => d.stage),
            stageIds: loaded.stages.map((s) => s.id),
          },
          initStage
        );
      })
      .catch((err) => {
        if (!cancelled) {
          loadError = err instanceof Error ? err.message : String(err);
        }
      });

    return () => {
      cancelled = true;
    };
  });

  $effect(() => {
    if (activeViewerToken === null) {
      activeViewerToken = viewerToken;
    }
    return () => {
      if (activeViewerToken === viewerToken) {
        activeViewerToken = null;
      }
    };
  });

  let draws = $derived(data?.draws ?? []);
  let stages = $derived(data?.stages ?? []);

  let selectedDraw = $derived<FrameDraw | null>(
    draws.length > 0 ? draws[Math.max(0, Math.min(selectedIdx, draws.length - 1))] : null
  );

  let layout = $derived<FrameNavLayout>({
    drawStages: draws.map((d) => d.stage),
    stageIds: stages.map((s) => s.id),
  });

  let selectedStage = $derived<FrameStage | null>(
    stages.find((s) => s.id === nav.stageId) ?? null
  );

  let activeStageIdx = $derived.by(() => {
    if (!selectedStage) return 0;
    const idx = stages.findIndex((s) => s.id === selectedStage.id);
    return idx >= 0 ? idx : 0;
  });

  // Draw indices of the selected stage; its end picture is the frame after its last draw, its
  // start picture the end picture of the stage before it (the cleared frame for the first).
  let stageRange = $derived(stageDrawRange(layout, nav.stageId));
  let stageFirstDrawN = $derived(stageRange ? draws[stageRange[0]].n : null);
  let stageLastDrawN = $derived(stageRange ? draws[stageRange[1]].n : null);
  let startStage = $derived<FrameStage | null>(
    stages.find((s) => s.id === previousStageId(layout, nav.stageId)) ?? null
  );
  // Colour of the frame's first clear, shown as the start of the first stage.
  let clearColor = $derived(
    data?.events?.find((ev) => ev.type === 'clear' && typeof ev.color === 'string')?.color ?? null
  );

  // Progress inside the selected stage: 0 at its start, all its draws at its end. Null when no
  // stage is active (finished frame, video).
  let stageProgress = $derived.by(() => {
    if (!stageRange || viewMode === 'frame' || viewMode === 'video') return null;
    const total = stageRange[1] - stageRange[0] + 1;
    if (viewMode === 'start') return { done: 0, total };
    if (viewMode === 'stage') return { done: total, total };
    return { done: Math.max(0, Math.min(total, selectedIdx - stageRange[0] + 1)), total };
  });

  /** Filled share of a stage's segment in the progress strip. */
  function stageFill(stageIndex: number): number {
    if (viewMode === 'frame' || viewMode === 'video') return 1;
    if (stageIndex < activeStageIdx) return 1;
    if (stageIndex > activeStageIdx || !stageProgress) return 0;
    return stageProgress.done / stageProgress.total;
  }

  // The play button: the stage it plays and its label.
  let playStageId = $derived(playTarget(nav, layout));
  let playsNextStage = $derived(viewMode === 'stage' && playStageId !== null && playStageId !== nav.stageId);
  let replaysFromFirst = $derived(
    playsNextStage && layout.stageIds.indexOf(playStageId ?? '') < layout.stageIds.indexOf(nav.stageId ?? '')
  );
  let playLabel = $derived(
    replaysFromFirst
      ? `↺ Replay from ${playStageId}`
      : playsNextStage
        ? `▶ Play next stage ${playStageId}`
        : `▶ Play stage ${playStageId ?? ''}`
  );
  let canStepBack = $derived(!(viewMode === 'start' && selectedIdx === 0) && draws.length > 0);
  let canStepForward = $derived(
    draws.length > 0 && !(viewMode === 'stage' && nextStageId(layout, nav.stageId) === null)
  );

  let groupedStages = $derived.by(() => {
    if (!data) return [] as { stage: FrameStage; items: { draw: FrameDraw; index: number }[] }[];
    const byStage = new Map<string, { draw: FrameDraw; index: number }[]>();
    data.draws.forEach((draw, index) => {
      let bucket = byStage.get(draw.stage);
      if (!bucket) {
        bucket = [];
        byStage.set(draw.stage, bucket);
      }
      bucket.push({ draw, index });
    });
    return data.stages.map((stage) => ({
      stage,
      items: byStage.get(stage.id) ?? [],
    }));
  });

  let eventsByAfterDraw = $derived.by(() => {
    const map = new Map<number, FrameEvent[]>();
    if (!data?.events) return map;
    for (const ev of data.events) {
      let arr = map.get(ev.afterDraw);
      if (!arr) {
        arr = [];
        map.set(ev.afterDraw, arr);
      }
      arr.push(ev);
    }
    return map;
  });

  let mergedStateRows = $derived.by(() => {
    if (!selectedDraw) return [] as { key: string; value: string; changed: boolean }[];
    const state = selectedDraw.state ?? {};
    const delta = selectedDraw.stateDelta ?? {};
    const keys = new Set<string>([...Object.keys(state), ...Object.keys(delta)]);
    const rows = Array.from(keys).map((key) => {
      const changed = Object.prototype.hasOwnProperty.call(delta, key);
      const rawVal = changed ? delta[key] : state[key];
      return {
        key,
        value: String(rawVal),
        changed,
      };
    });
    rows.sort((a, b) => {
      if (a.changed !== b.changed) return a.changed ? -1 : 1;
      return a.key.localeCompare(b.key);
    });
    return rows;
  });

  let deltaCount = $derived(
    selectedDraw ? Object.keys(selectedDraw.stateDelta ?? {}).length : 0
  );

  // The picture of each view; no view falls back to the picture of another one.
  let mainImageUrl = $derived.by(() => {
    if (!data) return '';
    if (viewMode === 'frame') return bundleAssetUrl(data.capture.final);
    if (viewMode === 'stage') return selectedStage ? bundleAssetUrl(selectedStage.image) : '';
    if (viewMode === 'start') return startStage ? bundleAssetUrl(startStage.image) : '';
    return selectedDraw ? bundleAssetUrl(selectedDraw.thumb) : '';
  });

  let mainImageAlt = $derived.by(() => {
    if (!data) return 'Frame capture';
    if (viewMode === 'frame') {
      return `Finished frame after all ${stages.length} stages (${data.capture.width}x${data.capture.height})`;
    }
    if (viewMode === 'stage') {
      return selectedStage ? `End of stage ${selectedStage.id}: ${selectedStage.label}` : 'No stage selected';
    }
    if (viewMode === 'start') {
      return selectedStage
        ? `Start of stage ${selectedStage.id}: ${startStage ? `end of stage ${startStage.id}` : 'the cleared frame'}`
        : 'No stage selected';
    }
    return selectedDraw
      ? `Frame after draw #${selectedDraw.n} (${selectedDraw.api} ${selectedDraw.prim})`
      : 'No draw selected';
  });

  let viewportBoxMaxWidth = $derived.by(() => {
    const w = data?.capture.width || block.summary.width || 1600;
    const h = data?.capture.height || block.summary.height || 900;
    return Math.round(460 * (w / Math.max(1, h)));
  });

  let aspectRatioCss = $derived.by(() => {
    const w = data?.capture.width || block.summary.width || 1600;
    const h = data?.capture.height || block.summary.height || 900;
    return `${w} / ${h}`;
  });

  // Neighboring thumbnail and mask preloading for smooth scrubbing
  $effect(() => {
    if (!data || draws.length === 0) return;
    const lo = Math.max(0, selectedIdx - 4);
    const hi = Math.min(draws.length - 1, selectedIdx + 8);
    for (let i = lo; i <= hi; i += 1) {
      const thumbUrl = bundleAssetUrl(draws[i].thumb);
      if (!preloadedUrls.has(thumbUrl)) {
        preloadedUrls.add(thumbUrl);
        const img = new Image();
        img.src = thumbUrl;
      }
      if (showMask) {
        const maskUrl = bundleAssetUrl(draws[i].mask);
        if (!preloadedUrls.has(maskUrl)) {
          preloadedUrls.add(maskUrl);
          const mImg = new Image();
          mImg.src = maskUrl;
        }
      }
    }
  });

  // Preload the full-resolution start and end pictures of the selected stage (and of the stage
  // that the play button plays next), so the switch at a stage end does not flash.
  $effect(() => {
    if (!data) return;
    const wanted = [selectedStage, startStage, stages.find((st) => st.id === playStageId) ?? null];
    for (const st of wanted) {
      if (!st) continue;
      const url = bundleAssetUrl(st.image);
      if (preloadedUrls.has(url)) continue;
      preloadedUrls.add(url);
      const img = new Image();
      img.src = url;
    }
  });

  // Render accent-tinted changed-pixel mask onto canvas
  $effect(() => {
    const currentTheme = theme;
    void currentTheme;
    const canvas = maskCanvasEl;
    const draw = selectedDraw;
    const active = showMask && viewMode === 'draw' && draw !== null;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    if (!active || !draw || draw.changedPixels === 0) {
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      return;
    }

    const accentRaw = rootEl
      ? getComputedStyle(rootEl).getPropertyValue('--accent')
      : '#2563eb';
    const [ar, ag, ab] = parseCssColor(accentRaw || '#2563eb');
    const maskUrl = bundleAssetUrl(draw.mask);

    let cancelled = false;
    ctx.clearRect(0, 0, canvas.width, canvas.height);

    const img = new Image();
    img.onload = () => {
      if (cancelled || !maskCanvasEl) return;
      const w = img.naturalWidth || 1;
      const h = img.naturalHeight || 1;
      maskCanvasEl.width = w;
      maskCanvasEl.height = h;
      const c2d = maskCanvasEl.getContext('2d');
      if (!c2d) return;
      c2d.clearRect(0, 0, w, h);
      c2d.drawImage(img, 0, 0);
      try {
        const imgData = c2d.getImageData(0, 0, w, h);
        const px = imgData.data;
        for (let i = 0; i < px.length; i += 4) {
          const luma = px[i];
          if (luma > 2) {
            px[i] = ar;
            px[i + 1] = ag;
            px[i + 2] = ab;
            px[i + 3] = Math.min(225, Math.round(48 + luma * 0.7));
          } else {
            px[i + 3] = 0;
          }
        }
        c2d.putImageData(imgData, 0, 0);
      } catch {
        c2d.clearRect(0, 0, w, h);
      }
    };
    img.onerror = () => {
      if (!cancelled) {
        ctx.clearRect(0, 0, canvas.width, canvas.height);
      }
    };
    img.src = maskUrl;

    return () => {
      cancelled = true;
    };
  });

  // Playback steps through the selected stage and stops on its end picture.
  $effect(() => {
    if (!playing) return;
    const timer = window.setInterval(() => {
      nav = playTick(nav, layout);
    }, 160);
    return () => {
      window.clearInterval(timer);
    };
  });

  // Keep selected draw visible inside the draw list container without scrolling outer page
  $effect(() => {
    const idx = selectedIdx;
    const list = drawListEl;
    if (!list || draws.length === 0) return;
    tick().then(() => {
      const row = list.querySelector(`[data-draw-idx="${idx}"]`) as HTMLElement | null;
      if (!row) return;
      const rowTop = row.offsetTop;
      const rowBottom = rowTop + row.offsetHeight;
      const viewTop = list.scrollTop;
      const viewBottom = viewTop + list.clientHeight;
      if (rowTop < viewTop) {
        list.scrollTop = rowTop;
      } else if (rowBottom > viewBottom) {
        list.scrollTop = rowBottom - list.clientHeight;
      }
    });
  });

  // Keyboard navigation (ArrowLeft / ArrowRight for draws, Shift+Left / Shift+Right for stages)
  $effect(() => {
    const handleKeydown = (e: KeyboardEvent) => {
      if (activeViewerToken !== viewerToken || !data || draws.length === 0) return;
      if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return;
      const target = e.target as HTMLElement | null;
      if (target) {
        const tag = target.tagName;
        const inputType = tag === 'INPUT' ? (target as HTMLInputElement).type : '';
        if (
          tag === 'TEXTAREA' ||
          tag === 'SELECT' ||
          target.isContentEditable ||
          (tag === 'INPUT' && inputType !== 'range')
        ) {
          return;
        }
        // Only intercept plain range-input arrows if focus is inside this viewer
        if (tag === 'INPUT' && inputType === 'range' && !rootEl?.contains(target)) {
          return;
        }
      }
      e.preventDefault();
      if (e.shiftKey) {
        stepStage(e.key === 'ArrowRight' ? 1 : -1);
      } else {
        stepDraw(e.key === 'ArrowRight' ? 1 : -1);
      }
    };
    window.addEventListener('keydown', handleKeydown);
    return () => {
      window.removeEventListener('keydown', handleKeydown);
    };
  });

  function claimActive() {
    activeViewerToken = viewerToken;
  }

  // Applies a navigation step and opens the selected stage's group in the draw list.
  function applyNav(next: FrameNavState) {
    claimActive();
    nav = next;
    const stId = next.stageId;
    if (stId !== null && collapsedStages[stId]) {
      collapsedStages = { ...collapsedStages, [stId]: false };
    }
  }

  function selectDraw(idx: number) {
    applyNav(navSelectDraw(nav, layout, idx));
  }

  function stepDraw(delta: number) {
    applyNav(navStepDraw(nav, layout, delta));
  }

  function selectStage(stage: FrameStage) {
    applyNav(navSelectStage(nav, layout, stage.id));
  }

  function showStageEnd(stage: FrameStage) {
    applyNav(selectStageEnd(nav, layout, stage.id));
  }

  function stepStage(delta: number) {
    applyNav(navStepStage(nav, layout, delta));
  }

  function setView(mode: FrameViewMode) {
    applyNav(showView(nav, layout, mode));
  }

  function togglePlay() {
    applyNav(playing ? stopPlay(nav) : startPlay(nav, layout));
  }

  function toggleStageCollapse(stageId: string) {
    collapsedStages = { ...collapsedStages, [stageId]: !collapsedStages[stageId] };
  }

  function formatEventLabel(ev: FrameEvent): string {
    if (ev.type === 'clear') {
      const parts = ['clear'];
      if (ev.flags) parts.push(ev.flags);
      if (ev.color) parts.push(ev.color);
      if (typeof ev.z === 'number') parts.push(`z=${ev.z}`);
      return parts.join(' · ');
    }
    if (ev.type === 'viewport' && Array.isArray(ev.value)) {
      return `viewport · [${ev.value.join(', ')}]`;
    }
    if (ev.value !== undefined) {
      return `${ev.type} · ${typeof ev.value === 'string' ? ev.value : JSON.stringify(ev.value)}`;
    }
    return ev.type;
  }

  function matrixEntries(m: number[] | undefined): string[] {
    if (!Array.isArray(m) || m.length === 0) return [];
    return m.slice(0, 16).map((v) => {
      if (Math.abs(v) < 1e-6) return '0';
      if (Math.abs(v - Math.round(v)) < 1e-5) return String(Math.round(v));
      return v.toFixed(3);
    });
  }

  function stageDrawCount(stage: FrameStage): number {
    return Math.max(1, stage.lastDraw - stage.firstDraw + 1);
  }
</script>

<!-- svelte-ignore a11y_no_noninteractive_element_interactions -->
<section
  class="fv-root card"
  bind:this={rootEl}
  aria-label="Frame dissection viewer"
  onpointerdown={claimActive}
  onfocusin={claimActive}
>
  <header class="fv-header">
    <div class="fv-title-row">
      <span class="badge badge-dll">Frame Dissection</span>
      <span class="mono fv-meta-text">
        {block.summary.width}×{block.summary.height} · {block.summary.drawCount} draws · {block.summary.stageCount} stages
        {#if data}
          · {data.capture.pixelFormat} · frame #{data.capture.frameIndex}
        {/if}
      </span>
    </div>
    <div class="fv-hints faint">
      <span><kbd>←</kbd>/<kbd>→</kbd> draw</span>
      <span><kbd>Shift</kbd>+<kbd>←</kbd>/<kbd>→</kbd> stage</span>
    </div>
  </header>

  {#if loadError}
    <div class="card-body">
      <div class="notice-banner">Could not load frame capture ({block.src}): {loadError}</div>
    </div>
  {:else if !data}
    <div class="card-body">
      <p class="muted" style="margin: 0;">Loading frame capture…</p>
    </div>
  {:else}
    <!-- Proportional clickable stage strip -->
    <div class="fv-stage-section">
      <div class="fv-stage-strip" role="group" aria-label="Render stages">
        {#each stages as st, sIdx}
          {@const count = stageDrawCount(st)}
          {@const active = viewMode !== 'frame' && selectedStage?.id === st.id}
          <button
            type="button"
            class="fv-stage-seg"
            class:active
            class:whole={viewMode === 'frame'}
            style="flex: {count} 1 0; --stage-color: {stageColor(st.kind, sIdx)};"
            title="{st.id}: {st.label} ({st.kind}, draws {st.firstDraw}–{st.lastDraw}, {count} draws, trigger: {st.reason})"
            aria-pressed={active}
            onclick={() => selectStage(st)}
          >
            <span class="fv-stage-seg-id mono">{st.id}</span>
            <span class="fv-stage-seg-label">{st.label}</span>
          </button>
        {/each}
      </div>

      {#if viewMode === 'frame'}
        <div class="fv-stage-info">
          <span class="fv-stage-dot fv-dot-frame"></span>
          <strong>Finished frame</strong>
          <span class="muted">all {stages.length} stages, draws 1–{data.capture.drawCount}, as presented</span>
        </div>
      {:else if selectedStage}
        <div class="fv-stage-info">
          <span
            class="fv-stage-dot"
            style="background: {stageColor(selectedStage.kind, activeStageIdx)};"
          ></span>
          <span class="mono"><strong>{selectedStage.id}</strong></span>
          <span>{selectedStage.label}</span>
          <span class="badge badge-neutral">{selectedStage.kind}</span>
          <span class="muted">draws {selectedStage.firstDraw}–{selectedStage.lastDraw}</span>
          <span class="faint">({selectedStage.reason})</span>
          {#if selectedStage.dominantCallers.length > 0}
            <span class="fv-stage-callers">
              {#each selectedStage.dominantCallers as caller}
                <code class="fv-caller-pill">{caller}</code>
              {/each}
            </span>
          {/if}
        </div>
      {/if}
    </div>

    <!-- Timeline scrubber & transport controls -->
    <div class="fv-scrubber-bar">
      <div class="fv-transport">
        <button
          type="button"
          class="btn fv-btn-sm"
          disabled={activeStageIdx <= 0}
          onclick={() => stepStage(-1)}
          title="Previous stage (Shift+Left)"
          aria-label="Previous stage"
        >
          ⏮ Stage
        </button>
        <button
          type="button"
          class="btn fv-btn-sm"
          disabled={!canStepBack}
          onclick={() => stepDraw(-1)}
          title="Previous draw (Left Arrow)"
          aria-label="Previous draw"
        >
          ◀
        </button>
        <button
          type="button"
          class="btn fv-btn-sm"
          class:active={playing}
          disabled={!playing && playStageId === null}
          onclick={togglePlay}
          title={playing
            ? 'Pause playback'
            : `Play the draws of stage ${playStageId ?? ''}${playsNextStage || viewMode === 'frame' || viewMode === 'video' ? ' from its start' : ''}; stops at the end of the stage`}
          aria-label={playing ? 'Pause playback' : playLabel}
        >
          {playing ? '⏸ Pause' : playLabel}
        </button>
        <button
          type="button"
          class="btn fv-btn-sm"
          disabled={!canStepForward}
          onclick={() => stepDraw(1)}
          title="Next draw (Right Arrow)"
          aria-label="Next draw"
        >
          ▶
        </button>
        <button
          type="button"
          class="btn fv-btn-sm"
          disabled={activeStageIdx >= stages.length - 1}
          onclick={() => stepStage(1)}
          title="Next stage (Shift+Right)"
          aria-label="Next stage"
        >
          Stage ⏭
        </button>
      </div>

      <div class="fv-range-wrap">
        <!-- Stage segments by draw count: the frame's progress in a quiet tone, the active stage's
             progress in its colour. A segment click shows that stage's start. -->
        <div class="fv-progress" role="group" aria-label="Progress by stage">
          {#each stages as st, sIdx}
            {@const fill = stageFill(sIdx)}
            {@const isActive = viewMode !== 'frame' && viewMode !== 'video' && sIdx === activeStageIdx}
            <button
              type="button"
              class="fv-progress-seg"
              class:active={isActive}
              style="flex: {stageDrawCount(st)} 1 0; --stage-color: {stageColor(st.kind, sIdx)}; --fill: {(fill * 100).toFixed(2)}%;"
              title="{st.id}: {st.label} ({stageDrawCount(st)} draws) · show the start of the stage"
              aria-label="Start of stage {st.id}"
              data-stage={st.id}
              data-fill={fill.toFixed(4)}
              onclick={() => selectStage(st)}
            ></button>
          {/each}
        </div>
        <input
          type="range"
          class="fv-range"
          min={-0.5}
          max={Math.max(0, draws.length - 0.5)}
          step="any"
          value={scrubberValue(nav, layout)}
          disabled={draws.length === 0}
          aria-label="Draw timeline scrubber"
          oninput={(e) => {
            const val = Number((e.currentTarget as HTMLInputElement).value);
            selectDraw(Math.round(val));
          }}
        />
      </div>

      <div class="fv-draw-counter mono">
        <span class="fv-counter-frame">
          {#if viewMode === 'start' && stageFirstDrawN !== null}
            Before draw {stageFirstDrawN} / {data.capture.drawCount}
          {:else if viewMode === 'stage' && stageLastDrawN !== null}
            After draw {stageLastDrawN} / {data.capture.drawCount}
          {:else if selectedDraw}
            Draw {selectedDraw.n} / {data.capture.drawCount}
          {:else}
            0 draws
          {/if}
        </span>
        {#if stageProgress && selectedStage}
          <span class="fv-counter-stage" style="--stage-color: {stageColor(selectedStage.kind, activeStageIdx)};">
            {selectedStage.id} · {stageProgress.done} / {stageProgress.total}
          </span>
        {/if}
      </div>
    </div>

    <!-- Main 2-column RenderDoc workspace -->
    <div class="fv-workspace">
      <div class="fv-left-col">
        <!-- Viewport toolbar -->
        <div class="fv-view-toolbar">
          <div class="fv-mode-pills" role="group" aria-label="Viewport picture">
            <button
              type="button"
              class="btn fv-btn-sm"
              class:active={viewMode === 'draw'}
              aria-pressed={viewMode === 'draw'}
              disabled={!selectedDraw}
              onclick={() => setView('draw')}
              title="Show the frame after the selected draw"
            >
              After draw {selectedDraw ? `#${selectedDraw.n}` : ''}
            </button>
            <button
              type="button"
              class="btn fv-btn-sm"
              class:active={viewMode === 'stage'}
              aria-pressed={viewMode === 'stage'}
              disabled={!selectedStage}
              onclick={() => setView('stage')}
              title="Show the frame at the end of stage {selectedStage?.id ?? ''}{stageLastDrawN !== null ? ` (after draw #${stageLastDrawN})` : ''}, full resolution"
            >
              End of stage {selectedStage?.id ?? ''}
            </button>
          </div>

          {#if viewMode === 'draw'}
            <div class="fv-overlay-toggles">
              <button
                type="button"
                class="btn fv-btn-sm"
                class:active={showMask}
                onclick={() => { showMask = !showMask; }}
                aria-pressed={showMask}
                title="Toggle changed-pixel mask overlay"
              >
                Mask
              </button>
              <button
                type="button"
                class="btn fv-btn-sm"
                class:active={showBbox}
                disabled={!selectedDraw?.bbox}
                onclick={() => { showBbox = !showBbox; }}
                aria-pressed={showBbox}
                title="Toggle changed-pixel bounding box"
              >
                BBox
              </button>
            </div>
          {/if}

          <div class="fv-mode-pills fv-whole-pills" role="group" aria-label="Whole frame">
            <button
              type="button"
              class="btn fv-btn-sm fv-btn-frame"
              class:active={viewMode === 'frame'}
              aria-pressed={viewMode === 'frame'}
              onclick={() => setView('frame')}
              title="Show the finished frame after all {stages.length} stages, as presented, full resolution"
            >
              Finished frame
            </button>
            {#if data.capture.assemblyVideo}
              <button
                type="button"
                class="btn fv-btn-sm"
                class:active={viewMode === 'video'}
                aria-pressed={viewMode === 'video'}
                onclick={() => setView(viewMode === 'video' ? 'draw' : 'video')}
                title="Video of the whole frame being drawn"
              >
                {viewMode === 'video' ? 'Exit assembly' : 'Watch assembly'}
              </button>
            {/if}
          </div>
        </div>

        <!-- Viewport display -->
        <div class="fv-viewport">
          {#if viewMode === 'video' && data.capture.assemblyVideo}
            <video
              class="fv-video"
              src={bundleAssetUrl(data.capture.assemblyVideo)}
              controls
              loop
              muted
              playsinline
              autoplay
              aria-label="Frame assembly video"
            ></video>
          {:else}
            <div
              class="fv-media-box"
              style="max-width: {viewportBoxMaxWidth}px; aspect-ratio: {aspectRatioCss};"
            >
              {#if mainImageUrl}
                <img class="fv-main-img" src={mainImageUrl} alt={mainImageAlt} />
              {:else if viewMode === 'start'}
                <div
                  class="fv-main-img fv-cleared"
                  style="background: {clearColor ?? 'var(--graph-bg)'};"
                  role="img"
                  aria-label={mainImageAlt}
                ></div>
              {/if}
              {#if viewMode !== 'draw' || selectedDraw}
                <span
                  class="fv-view-tag"
                  class:fv-tag-stage={viewMode === 'stage' || viewMode === 'start'}
                  class:fv-tag-frame={viewMode === 'frame'}
                  aria-hidden="true"
                >
                  {#if viewMode === 'frame'}
                    Finished frame
                  {:else if viewMode === 'stage'}
                    End of stage {selectedStage?.id ?? ''}
                  {:else if viewMode === 'start'}
                    Start of stage {selectedStage?.id ?? ''}
                  {:else if selectedDraw}
                    After draw #{selectedDraw.n} · {selectedDraw.stage}
                  {/if}
                </span>
              {/if}
              {#if viewMode === 'draw' && showMask}
                <canvas
                  class="fv-mask-canvas"
                  bind:this={maskCanvasEl}
                  aria-hidden="true"
                ></canvas>
              {/if}
              {#if viewMode === 'draw' && showBbox && selectedDraw?.bbox}
                {@const [x0, y0, x1, y1] = selectedDraw.bbox}
                {@const bx = Math.max(0, Math.min(1, x0))}
                {@const by = Math.max(0, Math.min(1, y0))}
                {@const bw = Math.max(0, Math.min(1, x1) - bx)}
                {@const bh = Math.max(0, Math.min(1, y1) - by)}
                <div
                  class="fv-bbox"
                  style="left: {bx * 100}%; top: {by * 100}%; width: {bw * 100}%; height: {bh * 100}%;"
                  aria-hidden="true"
                ></div>
              {/if}
            </div>
          {/if}
        </div>

        <!-- Viewport status line -->
        <div class="fv-viewport-status mono">
          {#if viewMode === 'video'}
            <span>Assembly video ({data.capture.assemblyVideo})</span>
          {:else if viewMode === 'frame'}
            <span>Finished frame, all {stages.length} stages · {data.capture.width}×{data.capture.height} · {data.capture.final}</span>
          {:else if viewMode === 'stage' && selectedStage}
            <span>
              {stageLastDrawN !== null ? `After draw #${stageLastDrawN}, end of stage ${selectedStage.id}` : `End of stage ${selectedStage.id}`}
              · {data.capture.width}×{data.capture.height} · {selectedStage.image}
            </span>
          {:else if viewMode === 'start' && selectedStage}
            <span>
              {stageFirstDrawN !== null ? `Before draw #${stageFirstDrawN}, start of stage ${selectedStage.id}` : `Start of stage ${selectedStage.id}`}
              {#if startStage}
                · end of stage {startStage.id} · {data.capture.width}×{data.capture.height} · {startStage.image}
              {:else}
                · cleared frame{clearColor ? ` (${clearColor})` : ''}
              {/if}
            </span>
          {:else if selectedDraw}
            <span>
              After draw #{selectedDraw.n} · {data.capture.thumbWidth}×{data.capture.thumbHeight}
              · {selectedDraw.changedPixels.toLocaleString()} changed px
              {#if selectedDraw.changedPixels === 0}
                <span class="fv-zero-tag">(0 px visible)</span>
              {/if}
              {#if selectedDraw.bbox}
                · bbox [{selectedDraw.bbox.map((v) => v.toFixed(2)).join(', ')}]
              {/if}
            </span>
          {/if}
        </div>

        <!-- Grouped draw call list -->
        <div class="fv-draw-list-wrap">
          <div class="fv-panel-title">
            <span>Draw Calls ({draws.length})</span>
            <span class="faint mono">Click a draw to inspect</span>
          </div>
          <div class="fv-draw-list" bind:this={drawListEl} role="listbox" aria-label="Grouped draw calls">
            {#if eventsByAfterDraw.has(0)}
              {#each eventsByAfterDraw.get(0) ?? [] as ev}
                <div class="fv-event-row mono">{formatEventLabel(ev)}</div>
              {/each}
            {/if}

            {#each groupedStages as grp, gIdx}
              {@const collapsed = Boolean(collapsedStages[grp.stage.id])}
              <div class="fv-stage-group">
                <div class="fv-stage-group-hdr">
                  <button
                    type="button"
                    class="fv-group-toggle"
                    onclick={() => toggleStageCollapse(grp.stage.id)}
                    aria-expanded={!collapsed}
                  >
                    <span class="fv-caret">{collapsed ? '▸' : '▾'}</span>
                    <span
                      class="fv-stage-dot"
                      style="background: {stageColor(grp.stage.kind, gIdx)};"
                    ></span>
                    <span class="mono"><strong>{grp.stage.id}</strong></span>
                    <span class="fv-group-label">{grp.stage.label}</span>
                    <span class="badge badge-neutral">{grp.items.length}</span>
                  </button>
                  <button
                    type="button"
                    class="fv-group-img-btn"
                    class:active={viewMode === 'stage' && selectedStage?.id === grp.stage.id}
                    onclick={() => showStageEnd(grp.stage)}
                    title="Show the frame at the end of stage {grp.stage.id}, full resolution"
                  >
                    End of stage
                  </button>
                </div>

                {#if !collapsed}
                  {#each grp.items as { draw, index }}
                    {@const isSelected = viewMode === 'draw' && index === selectedIdx}
                    {@const zeroChanged = draw.changedPixels === 0}
                    <button
                      type="button"
                      class="fv-draw-row"
                      class:selected={isSelected}
                      class:dimmed={zeroChanged}
                      data-draw-idx={index}
                      role="option"
                      aria-selected={isSelected}
                      onclick={() => selectDraw(index)}
                    >
                      <span class="fv-dr-n mono">#{draw.n}</span>
                      <span class="fv-dr-api mono" title={draw.api}>{draw.api}</span>
                      <span class="fv-dr-prim mono">{draw.prim} ×{draw.primCount}</span>
                      <span class="fv-dr-px mono">
                        {draw.changedPixels.toLocaleString()} px
                      </span>
                    </button>

                    {#if eventsByAfterDraw.has(draw.n)}
                      {#each eventsByAfterDraw.get(draw.n) ?? [] as ev}
                        <div class="fv-event-row mono">{formatEventLabel(ev)}</div>
                      {/each}
                    {/if}
                  {/each}
                {/if}
              </div>
            {/each}
          </div>
        </div>
      </div>

      <!-- Side inspector panel -->
      <aside class="fv-inspector" aria-label="Selected draw inspector">
        {#if !selectedDraw}
          <div class="fv-insp-empty muted">No draw selected.</div>
        {:else}
          <div class="fv-insp-block">
            <div class="fv-insp-hdr">
              <strong>Draw #{selectedDraw.n}</strong>
              <span class="badge badge-neutral mono">{selectedDraw.stage}</span>
            </div>
            <dl class="fv-kv-grid mono">
              <dt>API</dt>
              <dd>{selectedDraw.api}</dd>
              <dt>Primitive</dt>
              <dd>{selectedDraw.prim} ({selectedDraw.primCount})</dd>
              <dt>Vertices / Indices</dt>
              <dd>{selectedDraw.vertexCount ?? '—'} / {selectedDraw.indexCount ?? '—'}</dd>
              <dt>FVF</dt>
              <dd>{selectedDraw.fvf ?? '—'}</dd>
              <dt>Changed pixels</dt>
              <dd>{selectedDraw.changedPixels.toLocaleString()}</dd>
              <dt>Viewport</dt>
              <dd>
                {#if selectedDraw.viewport && selectedDraw.viewport.length >= 6}
                  {selectedDraw.viewport[0]}, {selectedDraw.viewport[1]} · {selectedDraw.viewport[2]}×{selectedDraw.viewport[3]} · z [{selectedDraw.viewport[4]}, {selectedDraw.viewport[5]}]
                {:else if selectedDraw.viewport}
                  [{selectedDraw.viewport.join(', ')}]
                {:else}
                  —
                {/if}
              </dd>
            </dl>
          </div>

          <div class="fv-insp-block">
            <div class="fv-insp-hdr">
              <strong>Pipeline State</strong>
              <span class="faint mono">
                {deltaCount > 0 ? `${deltaCount} changed` : 'no delta'} · {mergedStateRows.length} keys
              </span>
            </div>
            {#if mergedStateRows.length === 0}
              <div class="muted fv-empty-note">No recorded render state.</div>
            {:else}
              <div class="fv-state-scroll">
                <table class="fv-state-table mono">
                  <tbody>
                    {#each mergedStateRows as row}
                      <tr class:fv-state-delta={row.changed}>
                        <td class="fv-st-key">
                          {#if row.changed}
                            <span class="fv-delta-dot" title="Changed since previous draw">Δ</span>
                          {/if}
                          {row.key}
                        </td>
                        <td class="fv-st-val">{row.value}</td>
                      </tr>
                    {/each}
                  </tbody>
                </table>
              </div>
            {/if}
          </div>

          <div class="fv-insp-block">
            <div class="fv-insp-hdr">
              <strong>Bound Textures ({selectedDraw.textures.length})</strong>
            </div>
            {#if selectedDraw.textures.length === 0}
              <div class="muted fv-empty-note">None bound</div>
            {:else}
              <ul class="fv-tex-list mono">
                {#each selectedDraw.textures as tex}
                  <li>
                    <span class="badge badge-neutral">S{tex.stage}</span>
                    <span class="fv-tex-name" title={tex.name ?? tex.handle}>
                      {tex.name ?? tex.handle}
                    </span>
                    <span class="faint">{tex.width}×{tex.height} {tex.format}</span>
                  </li>
                {/each}
              </ul>
            {/if}
          </div>

          <details class="fv-insp-block fv-details">
            <summary class="fv-insp-hdr fv-details-summary">
              <strong>Matrices</strong>
              <span class="faint mono">
                W:{selectedDraw.transforms.world ?? '—'} V:{selectedDraw.transforms.view ?? '—'} P:{selectedDraw.transforms.projection ?? '—'}
              </span>
            </summary>
            <div class="fv-matrices-body">
              {#each [['World', selectedDraw.transforms.world], ['View', selectedDraw.transforms.view], ['Projection', selectedDraw.transforms.projection]] as [label, matIdx]}
                <div class="fv-mat-card">
                  <div class="fv-mat-title mono">
                    {label} {matIdx !== null ? `(#${matIdx})` : '(unset)'}
                  </div>
                  {#if typeof matIdx === 'number' && data.matrices[matIdx]}
                    <div class="fv-mat-grid mono">
                      {#each matrixEntries(data.matrices[matIdx]) as cell}
                        <span>{cell}</span>
                      {/each}
                    </div>
                  {/if}
                </div>
              {/each}
            </div>
          </details>

          <div class="fv-insp-block">
            <div class="fv-insp-hdr">
              <strong>Call Stack ({selectedDraw.stack.length})</strong>
              <span class="faint">innermost first</span>
            </div>
            {#if selectedDraw.stack.length === 0}
              <div class="muted fv-empty-note">No caller frames captured.</div>
            {:else}
              <ol class="fv-stack-list">
                {#each selectedDraw.stack as frame, sIdx}
                  <li class="fv-stack-item">
                    <div class="fv-stack-top">
                      <span class="fv-stack-idx mono faint">{sIdx}</span>
                      <span class="badge badge-neutral mono">{frame.module}</span>
                      {#if frame.symbolId}
                        <a class="fv-stack-fn mono" href={symbolHref(frame.symbolId)}>
                          {frame.function}
                        </a>
                      {:else if frame.file}
                        <a class="fv-stack-fn mono" href={fileHref(frame.file, frame.line ?? undefined)}>
                          {frame.function}
                        </a>
                      {:else}
                        <span class="fv-stack-fn mono">{frame.function}</span>
                      {/if}
                    </div>
                    {#if frame.file}
                      <a
                        class="fv-stack-file mono"
                        href={fileHref(frame.file, frame.line ?? undefined)}
                      >
                        {frame.file}{frame.line !== null ? `:${frame.line}` : ''}
                      </a>
                    {/if}
                  </li>
                {/each}
              </ol>
            {/if}
          </div>
        {/if}
      </aside>
    </div>
  {/if}

  {#if block.caption || block.recipe}
    <footer class="fv-footer">
      {#if block.caption}
        <div class="fv-caption">{block.caption}</div>
      {/if}
      {#if block.recipe}
        <div class="fv-recipe mono faint">
          Capture recipe:
          {#if block.recipe.startsWith('src/')}
            <a href={fileHref(block.recipe)}>{block.recipe}</a>
          {:else}
            <code>{block.recipe}</code>
          {/if}
        </div>
      {/if}
    </footer>
  {/if}
</section>

<style>
  .fv-root {
    margin: 1.25rem 0;
  }
  .fv-header {
    padding: 0.65rem 0.9rem;
    border-bottom: 1px solid var(--border);
    background: var(--bg-muted);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.5rem;
  }
  .fv-title-row {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.5rem;
  }
  .fv-meta-text {
    font-size: var(--fs-xs);
    color: var(--text-muted);
  }
  .fv-hints {
    display: flex;
    gap: 0.65rem;
    font-size: var(--fs-xs);
  }
  .fv-hints kbd {
    padding: 0.05rem 0.3rem;
    border: 1px solid var(--border-strong);
    background: var(--bg-elev);
    font-family: var(--font-mono);
    font-size: var(--fs-2xs);
  }

  .fv-stage-section {
    padding: 0.65rem 0.9rem;
    border-bottom: 1px solid var(--border);
    display: flex;
    flex-direction: column;
    gap: 0.45rem;
  }
  .fv-stage-strip {
    display: flex;
    width: 100%;
    gap: 2px;
    align-items: stretch;
  }
  .fv-stage-seg {
    min-width: 28px;
    padding: 0.35rem 0.45rem;
    border: 1px solid transparent;
    background: color-mix(in srgb, var(--stage-color) 20%, var(--bg-muted));
    color: var(--text);
    cursor: pointer;
    display: flex;
    align-items: center;
    gap: 0.3rem;
    overflow: hidden;
    font-size: var(--fs-xs);
    text-align: left;
    border-bottom: 3px solid var(--stage-color);
  }
  .fv-stage-seg:hover {
    background: color-mix(in srgb, var(--stage-color) 32%, var(--bg-muted));
  }
  .fv-stage-seg.active {
    background: color-mix(in srgb, var(--stage-color) 35%, var(--bg-elev));
    border-color: var(--stage-color);
    box-shadow: 0 0 0 1px var(--stage-color);
  }
  /* Finished frame shown: every stage is part of the picture, none is selected. */
  .fv-stage-seg.whole {
    background: color-mix(in srgb, var(--stage-color) 28%, var(--bg-muted));
    border-top-color: var(--amber);
  }
  .fv-stage-seg-id {
    font-weight: 700;
    flex-shrink: 0;
  }
  .fv-stage-seg-label {
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    color: var(--text-muted);
  }
  .fv-stage-info {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.4rem;
    font-size: var(--fs-sm);
  }
  .fv-stage-dot {
    width: 9px;
    height: 9px;
    border-radius: 50%;
    display: inline-block;
    flex-shrink: 0;
  }
  .fv-dot-frame {
    background: var(--amber);
  }
  .fv-stage-callers {
    display: inline-flex;
    flex-wrap: wrap;
    gap: 0.3rem;
    margin-left: auto;
  }
  .fv-caller-pill {
    font-size: var(--fs-2xs);
    padding: 0.08rem 0.35rem;
    background: var(--bg-muted);
    border: 1px solid var(--border);
  }

  .fv-scrubber-bar {
    padding: 0.55rem 0.9rem;
    border-bottom: 1px solid var(--border);
    background: var(--bg-muted);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.65rem;
  }
  .fv-transport {
    display: flex;
    align-items: center;
    gap: 0.3rem;
  }
  .fv-btn-sm {
    min-height: 30px;
    padding: 0 0.55rem;
    font-size: var(--fs-sm);
  }
  .fv-btn-sm:disabled {
    opacity: 0.45;
    cursor: default;
  }
  .fv-range-wrap {
    flex: 1;
    min-width: 160px;
    display: flex;
    flex-direction: column;
    gap: 3px;
  }
  .fv-progress {
    display: flex;
    gap: 2px;
    height: 10px;
    /* Lines up with the scrubber track, which stops half a thumb short of the ends. */
    margin: 0 7px;
  }
  .fv-progress-seg {
    position: relative;
    min-width: 10px;
    padding: 0;
    border: none;
    background: color-mix(in srgb, var(--stage-color) 16%, var(--bg-elev));
    cursor: pointer;
  }
  .fv-progress-seg::before {
    content: '';
    position: absolute;
    inset: 0 auto 0 0;
    width: var(--fill);
    background: color-mix(in srgb, var(--stage-color) 42%, var(--bg-elev));
  }
  .fv-progress-seg:hover {
    background: color-mix(in srgb, var(--stage-color) 28%, var(--bg-elev));
  }
  .fv-progress-seg.active {
    box-shadow: 0 0 0 1px var(--stage-color);
  }
  .fv-progress-seg.active::before {
    background: var(--stage-color);
  }
  .fv-range {
    width: 100%;
    accent-color: var(--accent);
    cursor: pointer;
  }
  .fv-draw-counter {
    font-size: var(--fs-xs);
    font-weight: 600;
    min-width: 150px;
    text-align: right;
    display: flex;
    flex-direction: column;
    gap: 1px;
  }
  .fv-counter-stage {
    color: color-mix(in srgb, var(--stage-color) 70%, var(--text));
  }

  .fv-workspace {
    display: grid;
    grid-template-columns: minmax(0, 1.38fr) minmax(320px, 1fr);
    align-items: stretch;
  }
  .fv-left-col {
    min-width: 0;
    border-right: 1px solid var(--border);
    display: flex;
    flex-direction: column;
  }

  .fv-view-toolbar {
    padding: 0.5rem 0.75rem;
    border-bottom: 1px solid var(--border);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.45rem;
  }
  .fv-mode-pills,
  .fv-overlay-toggles {
    display: flex;
    flex-wrap: wrap;
    gap: 0.3rem;
  }
  /* The whole-frame pictures sit apart from the draw and stage pictures. */
  .fv-whole-pills {
    margin-left: auto;
    padding-left: 0.6rem;
    border-left: 1px solid var(--border);
  }
  .fv-btn-frame.active {
    background: var(--amber-soft);
    border-color: var(--amber);
    color: var(--amber-text);
  }

  .fv-viewport {
    background: var(--graph-bg);
    padding: 0.65rem;
    display: flex;
    justify-content: center;
    align-items: center;
    border-bottom: 1px solid var(--border);
  }
  .fv-media-box {
    position: relative;
    width: 100%;
    background: #050811;
    overflow: hidden;
    border: 1px solid var(--border);
  }
  .fv-main-img {
    width: 100%;
    height: 100%;
    object-fit: contain;
    display: block;
  }
  .fv-video {
    width: 100%;
    max-height: 460px;
    background: #000;
    display: block;
  }
  /* Names the picture in the viewport: after a draw, end of a stage, or the finished frame. */
  .fv-view-tag {
    position: absolute;
    left: 8px;
    top: 8px;
    z-index: 3;
    padding: 2px 8px;
    background: rgba(4, 10, 20, 0.78);
    border: 1px solid var(--border-strong);
    color: #dbe7f5;
    font-family: var(--font-display);
    font-size: var(--fs-label);
    font-weight: 700;
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
    pointer-events: none;
  }
  .fv-tag-stage {
    border-color: var(--accent);
    color: #a8e2ff;
  }
  .fv-tag-frame {
    border-color: var(--amber);
    color: #ffcf8a;
  }
  .fv-mask-canvas {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    pointer-events: none;
  }
  .fv-bbox {
    position: absolute;
    border: 2px solid var(--accent);
    background: color-mix(in srgb, var(--accent) 12%, transparent);
    box-shadow: 0 0 0 1px rgba(0, 0, 0, 0.5);
    pointer-events: none;
  }

  .fv-viewport-status {
    padding: 0.35rem 0.75rem;
    font-size: var(--fs-xs);
    color: var(--text-muted);
    background: var(--bg-muted);
    border-bottom: 1px solid var(--border);
  }
  .fv-zero-tag {
    color: var(--warn-text);
  }

  .fv-draw-list-wrap {
    display: flex;
    flex-direction: column;
    min-height: 220px;
    flex: 1;
  }
  .fv-panel-title {
    padding: 0.45rem 0.75rem;
    border-bottom: 1px solid var(--border);
    background: var(--bg-muted);
    font-family: var(--font-display);
    font-size: var(--fs-label);
    letter-spacing: var(--ls-label);
    text-transform: uppercase;
    color: var(--text-muted);
    font-weight: 600;
    display: flex;
    justify-content: space-between;
    align-items: center;
  }
  .fv-panel-title .mono {
    font-size: var(--fs-2xs);
    letter-spacing: 0;
    text-transform: none;
  }
  .fv-draw-list {
    max-height: 300px;
    overflow-y: auto;
    position: relative;
  }
  .fv-stage-group-hdr {
    display: flex;
    align-items: center;
    justify-content: space-between;
    background: var(--bg-muted);
    border-bottom: 1px solid var(--border);
    position: sticky;
    top: 0;
    z-index: 2;
  }
  .fv-group-toggle {
    flex: 1;
    min-width: 0;
    border: none;
    background: transparent;
    color: var(--text);
    padding: 0.35rem 0.65rem;
    display: flex;
    align-items: center;
    gap: 0.4rem;
    cursor: pointer;
    font-size: var(--fs-xs);
    text-align: left;
  }
  .fv-group-toggle:hover {
    background: var(--accent-soft);
  }
  .fv-caret {
    width: 0.85rem;
    color: var(--text-faint);
    flex-shrink: 0;
  }
  .fv-group-label {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .fv-group-img-btn {
    border: none;
    border-left: 1px solid var(--border);
    background: transparent;
    color: var(--accent-text);
    padding: 0.35rem 0.55rem;
    font-size: var(--fs-2xs);
    cursor: pointer;
    flex-shrink: 0;
  }
  .fv-group-img-btn:hover,
  .fv-group-img-btn.active {
    background: var(--accent-soft);
  }
  .fv-group-img-btn.active {
    color: var(--accent-strong);
    font-weight: 600;
  }

  .fv-draw-row {
    width: 100%;
    border: none;
    border-bottom: 1px solid var(--border);
    background: transparent;
    color: var(--text);
    padding: 0.3rem 0.65rem 0.3rem 1.4rem;
    display: grid;
    grid-template-columns: 3.1rem minmax(0, 1.3fr) minmax(0, 1.2fr) 6.4rem;
    gap: 0.45rem;
    align-items: center;
    font-size: var(--fs-xs);
    text-align: left;
    cursor: pointer;
  }
  .fv-draw-row:hover {
    background: var(--bg-muted);
  }
  .fv-draw-row.selected {
    background: var(--accent-soft);
    color: var(--accent-text);
    font-weight: 600;
  }
  .fv-draw-row.dimmed {
    opacity: 0.52;
  }
  .fv-draw-row.dimmed.selected {
    opacity: 0.88;
  }
  .fv-dr-api,
  .fv-dr-prim {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .fv-dr-px {
    text-align: right;
  }
  .fv-event-row {
    padding: 0.22rem 0.65rem 0.22rem 1.4rem;
    font-size: var(--fs-2xs);
    color: var(--text-faint);
    background: var(--bg);
    border-bottom: 1px solid var(--border);
  }

  .fv-inspector {
    min-width: 0;
    max-height: 820px;
    overflow-y: auto;
    display: flex;
    flex-direction: column;
  }
  .fv-insp-empty {
    padding: 1rem;
  }
  .fv-insp-block {
    padding: 0.65rem 0.8rem;
    border-bottom: 1px solid var(--border);
  }
  .fv-insp-block:last-child {
    border-bottom: none;
  }
  .fv-insp-hdr {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 0.4rem;
    margin-bottom: 0.45rem;
    font-size: var(--fs-sm);
  }
  .fv-kv-grid {
    margin: 0;
    display: grid;
    grid-template-columns: 7.5rem minmax(0, 1fr);
    gap: 0.2rem 0.5rem;
    font-size: var(--fs-xs);
  }
  .fv-kv-grid dt {
    color: var(--text-faint);
  }
  .fv-kv-grid dd {
    margin: 0;
    word-break: break-word;
  }

  .fv-state-scroll {
    max-height: 210px;
    overflow-y: auto;
    border: 1px solid var(--border);
  }
  .fv-state-table {
    width: 100%;
    border-collapse: collapse;
    font-size: var(--fs-xs);
  }
  .fv-state-table td {
    padding: 0.22rem 0.45rem;
    border-bottom: 1px solid var(--border);
  }
  .fv-state-table tr:last-child td {
    border-bottom: none;
  }
  .fv-state-delta td {
    background: var(--accent-soft);
    color: var(--accent-text);
    font-weight: 600;
  }
  .fv-delta-dot {
    display: inline-block;
    margin-right: 0.25rem;
    font-weight: 700;
  }
  .fv-st-val {
    text-align: right;
    word-break: break-all;
  }

  .fv-empty-note {
    font-size: var(--fs-xs);
  }
  .fv-tex-list {
    margin: 0;
    padding: 0;
    list-style: none;
    display: flex;
    flex-direction: column;
    gap: 0.3rem;
    font-size: var(--fs-xs);
  }
  .fv-tex-list li {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.35rem;
  }
  .fv-tex-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    max-width: 100%;
  }

  .fv-details-summary {
    cursor: pointer;
    margin-bottom: 0;
  }
  .fv-details[open] .fv-details-summary {
    margin-bottom: 0.45rem;
  }
  .fv-matrices-body {
    display: flex;
    flex-direction: column;
    gap: 0.45rem;
  }
  .fv-mat-card {
    background: var(--bg-muted);
    border: 1px solid var(--border);
    padding: 0.4rem 0.5rem;
  }
  .fv-mat-title {
    font-size: var(--fs-2xs);
    color: var(--text-muted);
    margin-bottom: 0.25rem;
  }
  .fv-mat-grid {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 0.15rem 0.35rem;
    font-size: var(--fs-2xs);
    text-align: right;
  }

  .fv-stack-list {
    margin: 0;
    padding: 0;
    list-style: none;
    display: flex;
    flex-direction: column;
    gap: 0.38rem;
  }
  .fv-stack-item {
    padding: 0.3rem 0.45rem;
    border: 1px solid var(--border);
    background: var(--bg);
    display: flex;
    flex-direction: column;
    gap: 0.15rem;
  }
  .fv-stack-top {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 0.35rem;
    font-size: var(--fs-xs);
  }
  .fv-stack-idx {
    min-width: 1rem;
  }
  .fv-stack-fn {
    word-break: break-word;
    font-weight: 600;
  }
  .fv-stack-file {
    font-size: var(--fs-2xs);
    padding-left: 1.35rem;
    word-break: break-all;
  }

  .fv-footer {
    padding: 0.55rem 0.9rem;
    border-top: 1px solid var(--border);
    background: var(--bg-muted);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 0.5rem;
    font-size: var(--fs-sm);
  }
  .fv-caption {
    color: var(--text);
  }
  .fv-recipe {
    font-size: var(--fs-xs);
    margin-left: auto;
  }
  .fv-recipe code {
    padding: 0.08rem 0.3rem;
    background: var(--bg-elev);
  }

  @media (max-width: 1000px) {
    .fv-workspace {
      grid-template-columns: minmax(0, 1fr);
    }
    .fv-left-col {
      border-right: none;
      border-bottom: 1px solid var(--border);
    }
    .fv-inspector {
      max-height: none;
    }
  }
</style>
