// Selection and playback state of the frame viewer (FrameViewer.svelte), kept free of Svelte
// and the DOM so the rules can be tested on their own.
//
// The viewport shows one of four pictures:
//   draw   the frame after the selected draw call,
//   stage  the frame at the end of the selected stage (its last draw),
//   frame  the finished frame after all stages,
//   video  the assembly video of the whole frame.
// Only the "Finished frame" action shows the finished frame. Stepping and playing show draws,
// picking a stage keeps a stage-end view on the new stage, and playback never leaves the
// selected stage.

export type FrameViewMode = 'draw' | 'stage' | 'frame' | 'video';

export interface FrameNavState {
  /** Index of the selected draw in the draw list. */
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

/** Selects a draw (list click, scrubber, arrow keys) and shows the frame after it. */
export function selectDraw(state: FrameNavState, layout: FrameNavLayout, idx: number): FrameNavState {
  if (layout.drawStages.length === 0) return { ...state, playing: false };
  const drawIdx = Math.max(0, Math.min(idx, layout.drawStages.length - 1));
  return { drawIdx, stageId: layout.drawStages[drawIdx], mode: 'draw', playing: false };
}

export function stepDraw(state: FrameNavState, layout: FrameNavLayout, delta: number): FrameNavState {
  return selectDraw(state, layout, state.drawIdx + delta);
}

/**
 * Selects a stage and its first draw. A stage-end or finished-frame view moves to the end of
 * the new stage; a draw or video view shows the stage's first draw.
 */
export function selectStage(state: FrameNavState, layout: FrameNavLayout, stageId: string): FrameNavState {
  const range = stageDrawRange(layout, stageId);
  const keepsResult = state.mode === 'stage' || state.mode === 'frame';
  return {
    drawIdx: range ? range[0] : state.drawIdx,
    stageId,
    mode: keepsResult || !range ? 'stage' : 'draw',
    playing: false,
  };
}

export function stepStage(state: FrameNavState, layout: FrameNavLayout, delta: number): FrameNavState {
  if (layout.stageIds.length === 0) return state;
  const current = Math.max(0, state.stageId === null ? 0 : layout.stageIds.indexOf(state.stageId));
  const target = Math.max(0, Math.min(current + delta, layout.stageIds.length - 1));
  return selectStage(state, layout, layout.stageIds[target]);
}

/** Switches the viewport picture (the view buttons) without changing the selection. */
export function showView(state: FrameNavState, mode: FrameViewMode): FrameNavState {
  return { ...state, mode, playing: false };
}

/**
 * Plays the draws of the selected stage: from the selected draw, or from the stage's first
 * draw when the selected draw is its last one or lies outside it.
 */
export function startPlay(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  const range = stageDrawRange(layout, state.stageId);
  if (!range) return { ...state, playing: false };
  const [first, last] = range;
  const inside = state.drawIdx >= first && state.drawIdx < last;
  const drawIdx = inside ? state.drawIdx : first;
  return { ...state, drawIdx, mode: 'draw', playing: drawIdx < last };
}

/** One playback step; playback stops on the stage's last draw. */
export function playTick(state: FrameNavState, layout: FrameNavLayout): FrameNavState {
  if (!state.playing) return state;
  const range = stageDrawRange(layout, state.stageId);
  if (!range || state.drawIdx >= range[1]) return { ...state, playing: false };
  const drawIdx = state.drawIdx + 1;
  return { ...state, drawIdx, playing: drawIdx < range[1] };
}

export function stopPlay(state: FrameNavState): FrameNavState {
  return state.playing ? { ...state, playing: false } : state;
}
