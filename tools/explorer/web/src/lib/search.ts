import MiniSearch from 'minisearch';
import { loadRetailIndex, loadSearchCore, loadSearchMembers } from './data';
import type { RetailFunctionEntry, RetailIndex, RetailMatchResult, SearchItem } from './types';

const MODULE_OFFSET_RE = /^\s*([A-Za-z0-9_.-]+)\s*\+\s*(?:0x)?([0-9a-fA-F]+)\s*$/;
const ABS_ADDR_RE = /^\s*(?:0x)?([0-9a-fA-F]{6,8})\s*$/;

export function isRetailAddressQuery(query: string): boolean {
  const q = query.trim();
  if (!q) return false;
  if (MODULE_OFFSET_RE.test(q)) return true;
  if (/^0x[0-9a-fA-F]{6,8}$/.test(q)) return true;
  if (/^[0-9a-fA-F]{8}$/.test(q) && /[0-9]/.test(q)) return true;
  return false;
}

function findNearestLE(entries: RetailFunctionEntry[], addr: number): RetailFunctionEntry | null {
  let lo = 0;
  let hi = entries.length - 1;
  let best = -1;
  while (lo <= hi) {
    const mid = (lo + hi) >> 1;
    if (entries[mid].address <= addr) {
      best = mid;
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return best >= 0 ? entries[best] : null;
}

export function resolveRetailQuery(query: string, retailIndex: RetailIndex): RetailMatchResult[] {
  const bases = retailIndex.bases;
  const byModule = retailIndex.byModule;

  const aliasToMod = new Map<string, string>();
  for (const [mod, info] of Object.entries(bases)) {
    aliasToMod.set(mod.toLowerCase(), mod);
    aliasToMod.set(info.retailBinary.toLowerCase(), mod);
    for (const a of info.aliases) {
      aliasToMod.set(a.toLowerCase(), mod);
    }
  }

  const mOff = MODULE_OFFSET_RE.exec(query);
  if (mOff) {
    const modTok = mOff[1].toLowerCase();
    const offset = parseInt(mOff[2], 16);
    let mod = aliasToMod.get(modTok);
    if (!mod && !modTok.endsWith('.dll') && !modTok.endsWith('.exe')) {
      mod = aliasToMod.get(`${modTok}.dll`) || aliasToMod.get(`${modTok}.exe`);
    }
    if (!mod) return [];
    const info = bases[mod];
    const targetAddr = info.imageBase + offset;
    const hit = findNearestLE(byModule[mod] || [], targetAddr);
    return [
      {
        module: mod,
        retailBinary: info.retailBinary,
        queryAddress: `0x${targetAddr.toString(16).padStart(8, '0')}`,
        offset: `0x${offset.toString(16)}`,
        match: hit,
        delta: hit ? targetAddr - hit.address : null,
        matchedBy: 'function_start',
      },
    ];
  }

  const mAbs = ABS_ADDR_RE.exec(query);
  if (mAbs) {
    const targetAddr = parseInt(mAbs[1], 16);
    const results: RetailMatchResult[] = [];
    for (const [mod, info] of Object.entries(bases)) {
      if (targetAddr >= info.imageBase && targetAddr < info.end) {
        const hit = findNearestLE(byModule[mod] || [], targetAddr);
        results.push({
          module: mod,
          retailBinary: info.retailBinary,
          queryAddress: `0x${targetAddr.toString(16).padStart(8, '0')}`,
          offset: `0x${(targetAddr - info.imageBase).toString(16)}`,
          match: hit,
          delta: hit ? targetAddr - hit.address : null,
          matchedBy: 'function_start',
        });
      }
    }
    results.sort((a, b) => {
      if ((a.match === null) !== (b.match === null)) return a.match === null ? 1 : -1;
      const da = a.delta ?? 0x7fffffff;
      const db = b.delta ?? 0x7fffffff;
      if (da !== db) return da - db;
      return a.module.localeCompare(b.module);
    });
    return results;
  }

  return [];
}

class ExplorerSearchEngine {
  private ms: MiniSearch<SearchItem>;
  private coreLoaded = false;
  private membersLoaded = false;
  private corePromise: Promise<void> | null = null;
  private membersPromise: Promise<void> | null = null;
  private retailIndex: RetailIndex | null = null;

  constructor() {
    this.ms = new MiniSearch<SearchItem>({
      fields: ['name', 'shortName', 'sub', 'module', 'retail'],
      storeFields: ['id', 'kind', 'name', 'shortName', 'module', 'sub', 'target', 'retail'],
      searchOptions: {
        boost: { shortName: 3, name: 2.5, retail: 4, module: 0.8 },
        prefix: true,
        fuzzy: 0.15,
      },
    });
  }

  async ensureCore(): Promise<void> {
    if (this.coreLoaded) return;
    if (!this.corePromise) {
      this.corePromise = Promise.all([loadSearchCore(), loadRetailIndex()]).then(([items, retail]) => {
        this.ms.addAll(items);
        this.retailIndex = retail;
        this.coreLoaded = true;
      });
    }
    return this.corePromise;
  }

  async ensureMembers(): Promise<void> {
    await this.ensureCore();
    if (this.membersLoaded) return;
    if (!this.membersPromise) {
      this.membersPromise = loadSearchMembers().then((items) => {
        this.ms.addAll(items);
        this.membersLoaded = true;
      });
    }
    return this.membersPromise;
  }

  get hasMembers(): boolean {
    return this.membersLoaded;
  }

  getRetailIndex(): RetailIndex | null {
    return this.retailIndex;
  }

  searchText(query: string, limit = 60, kindFilter?: string): SearchItem[] {
    const q = query.trim();
    if (!q || !this.coreLoaded) return [];
    const candidateLimit = Math.max(limit * 3, 150);
    const raw = this.ms
      .search(q, {
        filter: kindFilter ? (doc) => matchesKindFilter(doc.kind, kindFilter) : undefined,
      })
      .slice(0, candidateLimit);

    const ql = q.toLowerCase();
    const matchTier = (item: { name?: string; shortName?: string }): number => {
      const n = (item.name ?? '').toLowerCase();
      const s = (item.shortName ?? '').toLowerCase();
      if (s === ql || n === ql) return 0;
      if ((s && s.startsWith(ql)) || (n && n.startsWith(ql))) return 1;
      return 2;
    };
    const isLayoutCheck = (item: { name?: string; shortName?: string }): boolean => {
      const n = (item.name ?? '').toLowerCase();
      const s = (item.shortName ?? '').toLowerCase();
      return n.includes('layoutcheck') || s.includes('layoutcheck');
    };

    raw.sort((a, b) => {
      const itemA = a as unknown as SearchItem;
      const itemB = b as unknown as SearchItem;
      const ta = matchTier(itemA);
      const tb = matchTier(itemB);
      if (ta !== tb) return ta - tb;

      const sa = isLayoutCheck(itemA) ? a.score * 0.1 : a.score;
      const sb = isLayoutCheck(itemB) ? b.score * 0.1 : b.score;
      if (sb !== sa) return sb - sa;
      return b.score - a.score;
    });

    return raw.slice(0, limit) as unknown as SearchItem[];
  }

  searchRetail(query: string): RetailMatchResult[] {
    if (!this.retailIndex) return [];
    return resolveRetailQuery(query, this.retailIndex);
  }
}

export function matchesKindFilter(kind: string, filter: string): boolean {
  if (!filter || filter === 'all') return true;
  if (filter === 'files') return kind === 'file' || kind === 'module';
  if (filter === 'ini') return kind === 'ini_key' || kind === 'ini_section';
  if (filter === 'symbols') {
    return !['file', 'module', 'ini_key', 'ini_section'].includes(kind);
  }
  return kind === filter;
}

export const searchEngine = new ExplorerSearchEngine();
