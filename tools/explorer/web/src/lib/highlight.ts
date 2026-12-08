import type { HighlighterCore, ThemedToken } from 'shiki/core';
import type { Theme } from './theme';
import { symbolHref } from './router';

let highlighterPromise: Promise<HighlighterCore> | null = null;

function getHighlighter(): Promise<HighlighterCore> {
  if (!highlighterPromise) {
    highlighterPromise = Promise.all([
      import('shiki/core'),
      import('shiki/engine/javascript'),
      import('shiki/langs/cpp.mjs'),
      import('shiki/themes/github-dark.mjs'),
      import('shiki/themes/github-light.mjs'),
    ]).then(([core, engine, cppLang, githubDark, githubLight]) =>
      core.createHighlighterCore({
        themes: [githubLight.default, githubDark.default],
        langs: [cppLang.default],
        engine: engine.createJavaScriptRegexEngine(),
      })
    );
  }
  return highlighterPromise;
}

function escapeHtml(text: string): string {
  return text
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

export interface CodeSpan {
  col: number; // 1-based column
  len: number;
  symbolId: string;
}

/**
 * Highlight C++ code with Shiki and optionally link known symbol spans per line.
 */
export async function highlightCppLines(
  code: string,
  theme: Theme,
  spansByLine?: Map<number, CodeSpan[]>,
  startLineNumber = 1
): Promise<string[]> {
  const hl = await getHighlighter();
  const shikiTheme = theme === 'dark' ? 'github-dark' : 'github-light';
  const { tokens } = hl.codeToTokens(code, {
    lang: 'cpp',
    theme: shikiTheme,
  });

  return tokens.map((lineTokens: ThemedToken[], idx: number) => {
    const lineNo = startLineNumber + idx;
    const lineSpans = spansByLine?.get(lineNo);
    if (!lineSpans || lineSpans.length === 0) {
      return lineTokens
        .map((t) => {
          const style = t.color ? ` style="color:${t.color}"` : '';
          return `<span${style}>${escapeHtml(t.content)}</span>`;
        })
        .join('');
    }

    // Build offset-based HTML pieces splitting tokens at span boundaries
    let col = 1; // 1-based character column
    const parts: string[] = [];
    for (const tok of lineTokens) {
      const text = tok.content;
      const tokStart = col;
      const tokEnd = col + text.length;
      const colorStyle = tok.color ? `color:${tok.color}` : '';

      // Find any spans overlapping [tokStart, tokEnd)
      const overlapping = lineSpans.filter((s) => s.col < tokEnd && s.col + s.len > tokStart);
      if (overlapping.length === 0) {
        parts.push(`<span${colorStyle ? ` style="${colorStyle}"` : ''}>${escapeHtml(text)}</span>`);
      } else {
        let cursor = tokStart;
        for (const sp of overlapping) {
          const sStart = Math.max(cursor, sp.col);
          const sEnd = Math.min(tokEnd, sp.col + sp.len);
          if (sStart > cursor) {
            const seg = text.slice(cursor - tokStart, sStart - tokStart);
            parts.push(`<span${colorStyle ? ` style="${colorStyle}"` : ''}>${escapeHtml(seg)}</span>`);
          }
          if (sEnd > sStart) {
            const seg = text.slice(sStart - tokStart, sEnd - tokStart);
            const href = symbolHref(sp.symbolId);
            const title = escapeHtml(sp.symbolId);
            parts.push(
              `<a class="code-sym-link" href="${href}" title="${title}"${colorStyle ? ` style="${colorStyle}"` : ''}>${escapeHtml(seg)}</a>`
            );
            cursor = sEnd;
          }
        }
        if (cursor < tokEnd) {
          const seg = text.slice(cursor - tokStart);
          parts.push(`<span${colorStyle ? ` style="${colorStyle}"` : ''}>${escapeHtml(seg)}</span>`);
        }
      }
      col = tokEnd;
    }
    return parts.join('');
  });
}
