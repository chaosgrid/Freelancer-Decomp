// Selection and playback state of the frame viewer (FrameViewer.svelte), kept free of Svelte
// and the DOM so the rules can be tested on their own.
//
// The viewport shows one of five pictures:
//   start  the frame before the selected stage's first draw: the full-resolution end picture of
//          the stage before it, or the cleared frame for the first stage,
//   draw   the frame after the selected draw call (per-draw thumbnail),
//   stage  the frame at the end of the selected stage, after its last draw (full resolution),
//   frame  the finished frame after all stages,
//   video  the assembly video of the whole frame.
//
// Stepping and playback move along one timeline. Per stage it runs: start, its draws, end; the
// end of a stage and the start of the next are the same picture, so both ends of every stage are
// full resolution. Selecting a stage shows its start. Playback runs one stage from where the
// viewer is to the end picture of that stage and stops there; at a stage's end, play runs the
// next stage. Only the "Finished frame" action shows the finished frame.

export type FrameViewMode = 'start' | 'draw' | 'stage' | 'frame' | 'video';

export interface FrameNavState {
  /**
   * Index of the selected draw in the draw list: the shown draw, the stage's first draw in the
   * start view, its last draw in the end view.
   */
  drawIdx: number;
  /** Id of the selected stage, or null when the capture has no stages. */
  stageId: string | null;
  mode: FrameViewMode;
  playing: boolean;
}

export interface FrameNavLayout {
  /** Stage id of each draw, in draw order. */
  drawStages: string[];
  /** Stage ids in frame order. */
  stageIds: string[];
}

/** First and last draw index of a stage, or null when the stage has no draws. */
export function stageDrawRange(layout: FrameNavLayout, stageId: string | null): [number, number] | null {
  if (stageId === null) return null;
  const first = layout.drawStages.indexOf(stageId);
  if (first < 0) return null;
  const last = layout.drawStages.lastIndexOf(stageId);
  return [first, last];
}

/** The stage after the given one, or null for the last stage. */
export function nextStageId(layout: FrameNavLayout, stageId: string | null): string | null {
  if (stageId === null) return null;
  const idx = layout.stageIds.indexOf(stageId);
  return idx >= 0 && idx + 1 < layout.stageIds.length ? layout.stageIds[idx + 1] : null;
}

/** The stage before the given one, or null for the first stage. */
export function previousStageId(layout: FrameNavLayout, stageId: string | null): string | null {
  if (stageId === null) return null;
  const idx = layout.stageIds.indexOf(stageId);
  return idx > 0 ? layout.stageIds[idx - 1] : null;
}

/**
 * The first draw of the frame, or the start of the initial stage when one is given.
 */
export function initialNavState(layout: FrameNavLayout, initialStage?: string): FrameNavState {
  const state: FrameNavState = {
    drawIdx: 0,
    stageId: layout.drawStages[0] ?? layout.stageIds[0] ?? null,
    mode: layout.drawStages.length > 0 ? 'draw' : 'stage',
    playing: false,
  };
  if (initialStage && layout.stageIds.includes(initialStage)) {
    return selectStage(state, layout, initialStage);
  }
  return state;
}

/** Selects a draw (list click, scrubber) and shows the frame after it. */
export function selectDraw(state: FrameNavState, layout: FrameNavLayout, idx: number): FrameNavState {
  if (layout.drawStages.length === 0) return { ...state, playing: false };
  const drawIdx = Math.max(0, Math.min(idx, layout.drawStages.length - 1));
  return { drawIdx, stageId: layout.drawStages[drawIdx], mode: 'draw', playing: false };
}

/** Shows the start of a stage: the frame before its first draw. */
export function selectStage(state: FrameNavState, layout: FrameNavLayout, stageId: string): FrameNavState {
  const range = stageDrawRange(layout, stageId);
  if (!range) return { drawIdx: state.drawIdx, stageId, mode: 'stage', playing: false };
  return { drawIdx: range[0], stageId, mode: 'start', playing: false };
}

/** Shows the end of a stage: the frame after its last draw, full resolution. */
export function selectStageEnd(state: FrameNavState, layout: FrameNavLayout, stageId: string): FrameNavState {
  const range = stageDrawRange(layout, stageId);
  return { drawIdx: range ? range[1] : state.drawIdx, stageId, mode: 'stage', playing: false };
}

/** One step forward along the timeline: start, draws, end of each stage in turn. */
function stepForward(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  const range = stageDrawRange(layout, state.stageId);
  if (state.mode === 'start' && range) return { ...state, drawIdx: range[0], mode: 'draw', playing: false };
  if (state.mode === 'stage') {
    // The end of a stage is the start of the next: the next step is the next stage's first draw.
    const next = nextStageId(layout, state.stageId);
    const nextRange = stageDrawRange(layout, next);
    return nextRange ? selectDraw(state, layout, nextRange[0]) : { ...state, playing: false };
  }
  if (state.mode === 'draw' && range && state.drawIdx === range[1]) {
    return selectStageEnd(state, layout, state.stageId as string);
  }
  return selectDraw(state, layout, state.drawIdx + 1);
}

/** One step backward along the timeline. */
function stepBackward(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  const range = stageDrawRange(layout, state.stageId);
  if (state.mode === 'stage' && range) return selectDraw(state, layout, range[1]);
  if (state.mode === 'start') {
    // The start of a stage is the end of the previous: the step before is its last draw.
    return state.drawIdx > 0 ? selectDraw(state, layout, state.drawIdx - 1) : { ...state, playing: false };
  }
  if (state.mode === 'draw' && range && state.drawIdx === range[0]) {
    return selectStage(state, layout, state.stageId as string);
  }
  return selectDraw(state, layout, state.drawIdx - 1);
}

/** Arrow keys and the draw step buttons. */
export function stepDraw(state: FrameNavState, layout: FrameNavLayout, delta: number): FrameNavState {
  if (layout.drawStages.length === 0) return { ...state, playing: false };
  if (state.mode === 'frame' || state.mode === 'video') return selectDraw(state, layout, state.drawIdx + delta);
  let s = state;
  for (let i = 0; i < Math.abs(delta); i += 1) s = delta > 0 ? stepForward(s, layout) : stepBackward(s, layout);
  return { ...s, playing: false };
}

export function stepStage(state: FrameNavState, layout: FrameNavLayout, delta: number): FrameNavState {
  if (layout.stageIds.length === 0) return state;
  const current = Math.max(0, state.stageId === null ? 0 : layout.stageIds.indexOf(state.stageId));
  const target = Math.max(0, Math.min(current + delta, layout.stageIds.length - 1));
  return selectStage(state, layout, layout.stageIds[target]);
}

/** Switches the viewport picture (the view buttons) without changing the selected stage. */
export function showView(state: FrameNavState, layout: FrameNavLayout, mode: FrameViewMode): FrameNavState {
  if (mode === 'stage' && state.stageId !== null) return selectStageEnd(state, layout, state.stageId);
  if (mode === 'start' && state.stageId !== null) return selectStage(state, layout, state.stageId);
  return { ...state, mode, playing: false };
}

/**
 * The stage the play button plays: the next stage at the end of a stage (the first stage again
 * at the end of the last one), otherwise the selected stage.
 */
export function playTarget(state: FrameNavState, layout: FrameNavLayout): string | null {
  if (state.mode === 'stage') {
    return nextStageId(layout, state.stageId) ?? layout.stageIds.find((id) => stageDrawRange(layout, id)) ?? null;
  }
  return stageDrawRange(layout, state.stageId) ? state.stageId : null;
}

/**
 * Starts playback. At the end of a stage it plays the next stage from its start; in a stage's
 * start or draw view it plays on from there; from the finished frame or the video it plays the
 * selected stage from its start. Playback ends on the stage's end picture.
 */
export function startPlay(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  const target = playTarget(state, layout);
  if (target === null) return { ...state, playing: false };
  if (state.mode === 'start' || state.mode === 'draw') {
    if (target === state.stageId) return { ...state, playing: true };
  }
  return { ...selectStage(state, layout, target), playing: true };
}

/** One playback step; playback stops on the end picture of the stage. */
export function playTick(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  if (!state.playing) return state;
  if (state.mode !== 'start' && state.mode !== 'draw') return { ...state, playing: false };
  const next = stepForward(state, layout);
  return { ...next, playing: next.mode !== 'stage' };
}

export function stopPlay(state: FrameNavState): FrameNavState {
  return state.playing ? { ...state, playing: false } : state;
}

/**
 * Scrubber position: a draw's index, or half a step before a stage's first draw (start) and
 * after its last draw (end), so the start and end views sit between draws.
 */
export function scrubberValue(state: FrameNavState, layout: FrameNavLayout): number {
  const range = stageDrawRange(layout, state.stageId);
  if (state.mode === 'start' && range) return range[0] - 0.5;
  if (state.mode === 'stage' && range) return range[1] + 0.5;
  return state.drawIdx;
}
