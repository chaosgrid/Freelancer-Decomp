<script lang="ts">
  import {
    EMBLEM_BOX,
    EMBLEM_PROMPT,
    EMBLEM_RIM,
    WORDMARK_SUBTITLE,
    WORDMARK_TITLE,
  } from '../lib/logo-paths';

  // Emblem (planet with amber rim and a >_ prompt in a target box), optionally followed by the
  // two-line wordmark. All colours come from the --logo-* theme variables in app.css.
  let {
    size = 36,
    wordmark = true,
  }: {
    size?: number;
    wordmark?: boolean;
  } = $props();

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
    <path
      d={EMBLEM_BOX}
      fill="none"
      stroke="var(--logo-box)"
      stroke-width="3"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
    <circle cx="32" cy="32" r="19" fill="var(--logo-planet)" />
    <path d={EMBLEM_RIM} fill="var(--logo-rim)" />
    <path
      d={EMBLEM_PROMPT}
      fill="none"
      stroke="var(--logo-cut)"
      stroke-width="4.6"
      stroke-linecap="round"
      stroke-linejoin="round"
    />
    <rect x="31" y="36.5" width="11" height="4.6" fill="var(--logo-cut)" />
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
