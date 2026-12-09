export type Theme = 'light' | 'dark';

const STORAGE_KEY = 'fl-explorer-theme';

export function getInitialTheme(): Theme {
  try {
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved === 'light' || saved === 'dark') return saved;
  } catch {
    // ignore storage errors
  }
  return 'dark';
}

/** Reads a theme variable from the document root (graphs take their colours from these). */
export function themeVar(name: string, fallback = ''): string {
  if (typeof document === 'undefined') return fallback;
  const value = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  return value || fallback;
}

/** Reads a pixel size of the type scale (for example `--fs-2xs`) as a number for canvas drawing. */
export function themeSize(name: string, fallback: number): number {
  const value = parseFloat(themeVar(name));
  return Number.isFinite(value) && value > 0 ? value : fallback;
}

export function applyTheme(theme: Theme): void {
  document.documentElement.dataset.theme = theme;
  try {
    localStorage.setItem(STORAGE_KEY, theme);
  } catch {
    // ignore storage errors
  }
}
