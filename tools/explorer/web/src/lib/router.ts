export type Route =
  | { view: 'overview'; process?: string }
  | { view: 'module'; module: string }
  | { view: 'subsystem'; module: string; path: string }
  | { view: 'file'; path: string; line?: number; endLine?: number }
  | { view: 'symbol'; symbolId: string }
  | { view: 'search'; query: string; tab?: string; ini?: string }
  | { view: 'guides' }
  | { view: 'guide'; slug: string };

export function parseHash(hash: string): Route {
  const cleaned = hash.replace(/^#\/?/, '');
  const [rawPath, rawQuery] = cleaned.split('?');
  const params = new URLSearchParams(rawQuery || '');
  const path = rawPath || 'overview';

  if (path === '' || path === 'overview') {
    return { view: 'overview', process: params.get('process') || undefined };
  }
  if (path.startsWith('module/')) {
    return { view: 'module', module: decodeURIComponent(path.slice('module/'.length)) };
  }
  if (path.startsWith('subsystem/')) {
    const rest = path.slice('subsystem/'.length);
    const slash = rest.indexOf('/');
    if (slash < 0) {
      return { view: 'subsystem', module: decodeURIComponent(rest), path: '' };
    }
    return {
      view: 'subsystem',
      module: decodeURIComponent(rest.slice(0, slash)),
      path: decodeURIComponent(rest.slice(slash + 1)),
    };
  }
  if (path.startsWith('file/')) {
    const filePath = decodeURIComponent(path.slice('file/'.length));
    const lineStr = params.get('line');
    let line: number | undefined;
    let endLine: number | undefined;
    if (lineStr) {
      const m = /^(\d+)(?:-(\d+))?$/.exec(lineStr.trim());
      if (m) {
        const start = parseInt(m[1], 10);
        const end = m[2] ? parseInt(m[2], 10) : undefined;
        if (Number.isFinite(start) && start > 0) {
          line = start;
          if (end !== undefined && Number.isFinite(end) && end >= start) {
            endLine = end;
          }
        }
      }
    }
    return { view: 'file', path: filePath, line, endLine };
  }
  if (path.startsWith('symbol/')) {
    return { view: 'symbol', symbolId: decodeURIComponent(path.slice('symbol/'.length)) };
  }
  if (path === 'search') {
    return {
      view: 'search',
      query: params.get('q') || '',
      tab: params.get('tab') || undefined,
      ini: params.get('ini') || undefined,
    };
  }
  if (path === 'guides' || path === 'stories') {
    return { view: 'guides' };
  }
  if (path.startsWith('guide/')) {
    return { view: 'guide', slug: decodeURIComponent(path.slice('guide/'.length)) };
  }
  if (path.startsWith('story/')) {
    return { view: 'guide', slug: decodeURIComponent(path.slice('story/'.length)) };
  }
  return { view: 'overview' };
}

export function routeToHash(route: Route): string {
  switch (route.view) {
    case 'overview':
      return route.process ? `#/overview?process=${encodeURIComponent(route.process)}` : '#/overview';
    case 'module':
      return `#/module/${encodeURIComponent(route.module)}`;
    case 'subsystem':
      return route.path
        ? `#/subsystem/${encodeURIComponent(route.module)}/${encodeURIComponent(route.path)}`
        : `#/subsystem/${encodeURIComponent(route.module)}`;
    case 'file': {
      const encoded = route.path
        .split('/')
        .map((s) => encodeURIComponent(s))
        .join('/');
      if (route.line) {
        const range =
          route.endLine && route.endLine > route.line
            ? `${route.line}-${route.endLine}`
            : `${route.line}`;
        return `#/file/${encoded}?line=${range}`;
      }
      return `#/file/${encoded}`;
    }
    case 'symbol':
      return `#/symbol/${encodeURIComponent(route.symbolId)}`;
    case 'search': {
      const sp = new URLSearchParams();
      if (route.query) sp.set('q', route.query);
      if (route.tab) sp.set('tab', route.tab);
      if (route.ini) sp.set('ini', route.ini);
      const qs = sp.toString();
      return qs ? `#/search?${qs}` : '#/search';
    }
    case 'guides':
      return '#/guides';
    case 'guide':
      return `#/guide/${encodeURIComponent(route.slug)}`;
  }
}

export function navigate(route: Route): void {
  const target = routeToHash(route);
  if (window.location.hash !== target) {
    window.location.hash = target;
  }
}

export function fileHref(path: string, line?: number, endLine?: number): string {
  return routeToHash({ view: 'file', path, line, endLine });
}

export function symbolHref(symbolId: string): string {
  return routeToHash({ view: 'symbol', symbolId });
}

export function moduleHref(moduleName: string): string {
  return routeToHash({ view: 'module', module: moduleName });
}

export function subsystemHref(moduleName: string, path: string): string {
  return routeToHash({ view: 'subsystem', module: moduleName, path });
}

export function guideHref(slug: string): string {
  return routeToHash({ view: 'guide', slug });
}
