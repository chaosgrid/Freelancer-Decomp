import type { HighlighterCore, ThemedToken, ThemeRegistration } from 'shiki/core';
import type { Theme } from './theme';
import { symbolHref } from './router';

let highlighterPromise: Promise<HighlighterCore> | null = null;

const v = (name: string) => `var(--syn-${name})`;

// One theme for both colour schemes: token colours are the --syn-* theme variables in app.css
// (keywords amber, types cyan, comments muted), so the code follows the light/dark switch.
const EXPLORER_THEME: ThemeRegistration = {
  name: 'fl-explorer',
  type: 'dark',
  colors: {
    'editor.foreground': v('fg'),
    'editor.background': 'var(--bg-code)',
  },
  tokenColors: [
    { scope: ['comment', 'punctuation.definition.comment'], settings: { foreground: v('comment') } },
    {
      scope: ['string', 'string.quoted', 'constant.character', 'punctuation.definition.string'],
      settings: { foreground: v('string') },
    },
    { scope: ['constant.numeric'], settings: { foreground: v('number') } },
    {
      scope: [
        'keyword',
        'storage.type',
        'storage.modifier',
        'constant.language',
        'variable.language.this',
        'keyword.operator.cast',
        'keyword.operator.new',
        'keyword.operator.delete',
        'keyword.operator.sizeof',
        'keyword.operator.alignof',
        'keyword.operator.typeid',
        'keyword.operator.wordlike',
      ],
      settings: { foreground: v('keyword') },
    },
    {
      scope: ['keyword.control.directive', 'punctuation.definition.directive', 'meta.preprocessor'],
      settings: { foreground: v('preproc') },
    },
    {
      scope: ['meta.preprocessor.include string', 'string.quoted.other.lt-gt.include'],
      settings: { foreground: v('string') },
    },
    {
      scope: [
        'entity.name.type',
        'entity.name.class',
        'entity.name.scope-resolution',
        'entity.other.inherited-class',
        'support.type',
        'support.class',
        'storage.type.user-defined',
      ],
      settings: { foreground: v('type') },
    },
    {
      scope: ['keyword.operator', 'punctuation', 'entity.name.function', 'variable', 'meta.preprocessor.macro entity.name.function'],
      settings: { foreground: v('fg') },
    },
  ],
};

function getHighlighter(): Promise<HighlighterCore> {
  if (!highlighterPromise) {
    highlighterPromise = Promise.all([
      import('shiki/core'),
      import('shiki/engine/javascript'),
      import('shiki/langs/cpp.mjs'),
    ]).then(([core, engine, cppLang]) =>
      core.createHighlighterCore({
        themes: [EXPLORER_THEME],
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
  // The colours are theme variables, so the result does not depend on the active theme; callers
  // still pass it so that they re-render on a switch.
  void theme;
  const hl = await getHighlighter();
  const { tokens } = hl.codeToTokens(code, {
    lang: 'cpp',
    theme: EXPLORER_THEME.name!,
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
