import type {
  FileDetail,
  FrameCaptureData,
  IniIndex,
  ModuleDetail,
  OverviewData,
  RetailIndex,
  SearchItem,
  GuideDetail,
  GuideIndex,
  SymbolRecord,
} from './types';

const cache = new Map<string, Promise<unknown>>();

function fetchJson<T>(relPath: string): Promise<T> {
  const existing = cache.get(relPath);
  if (existing) return existing as Promise<T>;
  const promise = fetch(`./data/${relPath}`).then(async (res) => {
    if (!res.ok) {
      cache.delete(relPath);
      throw new Error(`Failed to load ${relPath} (HTTP ${res.status})`);
    }
    return (await res.json()) as T;
  });
  cache.set(relPath, promise);
  return promise;
}

export function loadOverview(): Promise<OverviewData> {
  return fetchJson<OverviewData>('overview.json');
}

export function loadSymbolMap(): Promise<Record<string, string>> {
  return fetchJson<Record<string, string>>('symbol_map.json');
}

export function loadModuleDetail(moduleName: string): Promise<ModuleDetail> {
  return fetchJson<ModuleDetail>(`modules/${encodeURIComponent(moduleName)}.json`);
}

function hydrateSymbol(raw: Partial<SymbolRecord>): SymbolRecord {
  return {
    id: raw.id ?? '',
    name: raw.name ?? '',
    qualifiedName: raw.qualifiedName ?? raw.name ?? '',
    kind: raw.kind ?? '',
    module: raw.module ?? '',
    isThirdParty: Boolean(raw.isThirdParty),
    parentId: raw.parentId ?? null,
    declaration: raw.declaration ?? { file: '', line: 1, col: 1 },
    definition: raw.definition ?? null,
    body: raw.body ?? null,
    access: raw.access ?? null,
    virtual: Boolean(raw.virtual),
    pureVirtual: Boolean(raw.pureVirtual),
    static: Boolean(raw.static),
    const: Boolean(raw.const),
    type: raw.type ?? '',
    returnType: raw.returnType ?? '',
    displayName: raw.displayName ?? '',
    offset: raw.offset ?? null,
    size: raw.size ?? null,
    enumValue: raw.enumValue ?? null,
    retailAddress: raw.retailAddress ?? null,
    docComment: raw.docComment ?? '',
    bases: raw.bases ?? [],
    derived: raw.derived ?? [],
    overrides: raw.overrides ?? [],
    overriddenBy: raw.overriddenBy ?? [],
    fields: raw.fields ?? [],
    methods: raw.methods ?? [],
    nestedTypes: raw.nestedTypes ?? [],
    enumerators: raw.enumerators ?? [],
    usedBy: raw.usedBy ?? [],
    refCount: raw.refCount ?? 0,
    guides: raw.guides ?? [],
  };
}

export function loadModuleSymbols(moduleName: string): Promise<Record<string, Partial<SymbolRecord>>> {
  return fetchJson<Record<string, Partial<SymbolRecord>>>(`symbols/${encodeURIComponent(moduleName)}.json`);
}

export async function loadSymbol(symbolId: string): Promise<SymbolRecord | null> {
  const map = await loadSymbolMap();
  let mod = map[symbolId];
  if (!mod) {
    // Fallback case-insensitive lookup
    const low = symbolId.toLowerCase();
    for (const [k, v] of Object.entries(map)) {
      if (k.toLowerCase() === low) {
        symbolId = k;
        mod = v;
        break;
      }
    }
  }
  if (!mod) return null;
  const shard = await loadModuleSymbols(mod);
  const raw = shard[symbolId];
  return raw ? hydrateSymbol(raw) : null;
}

export function loadFileDetail(filePath: string): Promise<FileDetail> {
  const encoded = filePath
    .split('/')
    .map((seg) => encodeURIComponent(seg))
    .join('/');
  return fetchJson<FileDetail>(`files/${encoded}.json`);
}

export function loadSearchCore(): Promise<SearchItem[]> {
  return fetchJson<SearchItem[]>('search_core.json');
}

export function loadSearchMembers(): Promise<SearchItem[]> {
  return fetchJson<SearchItem[]>('search_members.json');
}

export function loadRetailIndex(): Promise<RetailIndex> {
  return fetchJson<RetailIndex>('retail_index.json');
}

export function loadIniIndex(): Promise<IniIndex> {
  return fetchJson<IniIndex>('ini_index.json');
}

export function loadGuidesIndex(): Promise<GuideIndex> {
  return fetchJson<GuideIndex>('guides/index.json');
}

export function loadGuideDetail(slug: string): Promise<GuideDetail> {
  return fetchJson<GuideDetail>(`guides/${encodeURIComponent(slug)}.json`);
}

export function loadFrameCapture(src: string): Promise<FrameCaptureData> {
  const encoded = src
    .split('/')
    .filter((seg) => seg.length > 0)
    .map((seg) => encodeURIComponent(seg))
    .join('/');
  return fetchJson<FrameCaptureData>(`guides/${encoded}`);
}
