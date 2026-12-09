<script lang="ts">
  import { EMBLEM, EMBLEM_SMALL, WORDMARK_SUBTITLE, WORDMARK_TITLE } from '../lib/logo-paths';

  // Emblem (helmet with a code listing on its visor), optionally followed by the two-line
  // wordmark. All colours come from the --logo-* theme variables in app.css. The jaw lines and
  // the chin slot are masked out of the shell, so the surface behind the logo shows through.
  // Where the theme gives an outline colour (the light theme's white shell), the shell gets an
  // outline drawn inside its edge and the jaw lines and chin slot are drawn in that colour.
  let {
    size = 36,
    wordmark = true,
  }: {
    size?: number;
    wordmark?: boolean;
  } = $props();

  // Under about 24 px the three code lines and the jaw lines do not survive.
  const SMALL_BELOW = 24;
  // Outline width in view box units: about 1 px at 16 px for the small drawing.
  const OUTLINE_WIDTH = 3;
  const OUTLINE_WIDTH_SMALL = 4;

  const uid = $props.id();
  const maskId = `logo-cut-${uid}`;
  const clipId = `logo-shell-${uid}`;
  let small = $derived(size < SMALL_BELOW);
  let emblem = $derived(small ? EMBLEM_SMALL : EMBLEM);
  let hasCuts = $derived(emblem.jaw !== null || emblem.chin !== null);

  // Wordmark scale relative to the emblem: at a 36 px emblem the title is 15 px high and the
  // subtitle 8 px high, as in the approved navbar.
  let titleHeight = $derived(Math.round(size * (15 / 36) * 100) / 100);
  let subtitleHeight = $derived(Math.round(size * (8 / 36) * 100) / 100);
  let titleWidth = $derived(
    (WORDMARK_TITLE.width / (WORDMARK_TITLE.maxY - WORDMARK_TITLE.minY)) * titleHeight
  );
  let subtitleWidth = $derived(
    (WORDMARK_SUBTITLE.width / (WORDMARK_SUBTITLE.maxY - WORDMARK_SUBTITLE.minY)) * subtitleHeight
  );
</script>

<span class="logo" style="gap: {Math.round(size / 3)}px;">
  <svg class="emblem" width={size} height={size} viewBox="0 0 64 64" aria-hidden="true">
    {#if hasCuts}
      <mask id={maskId}>
        <rect width="64" height="64" fill="#fff" />
        {#if emblem.jaw}
          <path
            d={emblem.jaw}
            stroke="#000"
            stroke-width={emblem.jawWidth}
            stroke-linecap="round"
          />
        {/if}
        {#if emblem.chin}
          <rect
            x={emblem.chin.x}
            y={emblem.chin.y}
            width={emblem.chin.width}
            height={emblem.chin.height}
            fill="#000"
          />
        {/if}
      </mask>
    {/if}
    <clipPath id={clipId}>
      <path d={emblem.shell} />
    </clipPath>
    <path
      d={emblem.shell}
      fill="var(--logo-shell)"
      mask={hasCuts ? `url(#${maskId})` : undefined}
    />
    <!-- Twice the width, clipped to the shell: the outline lies inside the edge. -->
    <path
      d={emblem.shell}
      fill="none"
      stroke="var(--logo-outline)"
      stroke-width={(small ? OUTLINE_WIDTH_SMALL : OUTLINE_WIDTH) * 2}
      clip-path="url(#{clipId})"
    />
    {#if emblem.jaw}
      <path d={emblem.jaw} stroke="var(--logo-outline)" stroke-width={emblem.jawWidth} stroke-linecap="round" />
    {/if}
    {#if emblem.chin}
      <rect
        x={emblem.chin.x}
        y={emblem.chin.y}
        width={emblem.chin.width}
        height={emblem.chin.height}
        fill="var(--logo-outline)"
      />
    {/if}
    <path d={emblem.visor} fill="var(--logo-visor)" />
    {#each emblem.lines as line, i (i)}
      <rect
        x={line.x}
        y={line.y}
        width={line.width}
        height={line.height}
        fill={line.colour === 'cyan' ? 'var(--logo-cyan)' : 'var(--logo-amber)'}
      />
    {/each}
  </svg>
  {#if wordmark}
    <span class="wordmark" style="gap: {Math.round(size * (5 / 36))}px;">
      <svg
        width={titleWidth}
        height={titleHeight}
        viewBox="0 {WORDMARK_TITLE.minY} {WORDMARK_TITLE.width} {WORDMARK_TITLE.maxY - WORDMARK_TITLE.minY}"
        aria-hidden="true"
      >
        <path d={WORDMARK_TITLE.d} fill="var(--logo-title)" />
      </svg>
      <svg
        width={subtitleWidth}
        height={subtitleHeight}
        viewBox="0 {WORDMARK_SUBTITLE.minY} {WORDMARK_SUBTITLE.width} {WORDMARK_SUBTITLE.maxY - WORDMARK_SUBTITLE.minY}"
        aria-hidden="true"
      >
        <path d={WORDMARK_SUBTITLE.d} fill="var(--logo-subtitle)" />
      </svg>
    </span>
  {/if}
</span>

<style>
  .logo {
    display: inline-flex;
    align-items: center;
    flex-shrink: 0;
  }
  .emblem {
    display: block;
    flex-shrink: 0;
  }
  .wordmark {
    display: inline-flex;
    flex-direction: column;
  }
  .wordmark svg {
    display: block;
  }
</style>
