export interface OverviewStats {
  moduleCount: number;
  fileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  classCount: number;
  functionCount: number;
  retailTaggedCount: number;
  iniKeyCount: number;
  iniSectionCount: number;
  clangErrors: number;
}

export interface GroupInfo {
  label: string;
  order: number;
}

export interface ProcessInfo {
  id: string;
  name: string;
  entryModule: string;
  description: string;
  linkedModules: string[];
  dacomLibraries: string[];
  runtimeLoadedModules: string[];
  staticLibraries: string[];
}

export interface ModuleDepSummary {
  target: string;
  kinds: string[];
  symbolRefCount: number;
}

export interface OverviewModule {
  name: string;
  kind: 'exe' | 'dll' | 'lib';
  group: string;
  summary: string;
  projectFile: string;
  sourceDir: string;
  isThirdParty: boolean;
  isResource: boolean;
  fileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  classCount: number;
  retailBinary: string | null;
  retailImageBase: string | null;
  dependencies: ModuleDepSummary[];
  dependentCount: number;
}

export interface OverviewData {
  schemaVersion: number;
  generatedAt: string;
  gitCommit: string;
  stats: OverviewStats;
  groups: Record<string, GroupInfo>;
  processes: ProcessInfo[];
  modules: OverviewModule[];
}

export interface SubsystemNode {
  path: string;
  name: string;
  parent: string | null;
  fileCount: number;
  lineCount: number;
  directFiles: string[];
  children: string[];
}

export interface ModuleFileEntry {
  path: string;
  subsystem: string;
  lines: number;
  isHeader: boolean;
  isThirdParty: boolean;
  symbolCount: number;
}

export interface DepSymbolRef {
  symbolId: string;
  name: string;
  kind: string;
  count: number;
}

export interface ModuleDepDetail {
  target?: string;
  source?: string;
  kinds: string[];
  symbolRefCount: number;
  topSymbols: DepSymbolRef[];
}

export interface ModuleSymbolSummary {
  symbolId: string;
  name: string;
  kind: string;
  file: string;
  line: number;
  refCount: number;
  methodCount?: number;
  fieldCount?: number;
  baseCount?: number;
  derivedCount?: number;
  retailAddress?: string | null;
}

export interface RetailBaseInfo {
  retailBinary: string;
  imageBase: number;
  imageBaseHex: string;
  end: number;
  endHex: string;
  endEstimated: boolean;
  aliases: string[];
}

export interface ModuleDetail {
  schemaVersion: number;
  name: string;
  kind: 'exe' | 'dll' | 'lib';
  group: string;
  summary: string;
  projectFile: string;
  sourceDir: string;
  isThirdParty: boolean;
  isResource: boolean;
  fileCount: number;
  ownFileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  retail: RetailBaseInfo | null;
  subsystems: SubsystemNode[];
  files: ModuleFileEntry[];
  topClasses: ModuleSymbolSummary[];
  symbols: ModuleSymbolSummary[];
  outgoingDeps: ModuleDepDetail[];
  incomingDeps: ModuleDepDetail[];
}

export interface SourceLoc {
  file: string;
  line: number;
  col: number;
}

export interface BaseEntry {
  symbolId: string | null;
  name: string;
  module: string | null;
  external: boolean;
  access: string;
}

export interface DerivedEntry {
  symbolId: string;
  name: string;
  module: string;
}

export interface OverrideEntry {
  symbolId: string | null;
  name: string;
  module: string | null;
  external?: boolean;
}

export interface FieldMember {
  symbolId: string;
  name: string;
  type: string;
  access: string;
  static: boolean;
  offset: number | null;
  line: number;
  doc?: string;
}

export interface MethodMember {
  symbolId: string;
  name: string;
  displayName: string;
  returnType: string;
  access: string;
  virtual: boolean;
  pureVirtual: boolean;
  static: boolean;
  const: boolean;
  kind: string;
  definition: SourceLoc | null;
  retailAddress: string | null;
  doc?: string;
}

export interface NestedTypeMember {
  symbolId: string;
  name: string;
  kind: string;
  access: string;
}

export interface EnumeratorMember {
  symbolId: string;
  name: string;
  value: number | null;
  line: number;
}

export interface UsedByEntry {
  file: string;
  module: string;
  count: number;
  lines: number[];
}

export interface SymbolRecord {
  id: string;
  name: string;
  qualifiedName: string;
  kind: string;
  module: string;
  isThirdParty: boolean;
  parentId: string | null;
  declaration: SourceLoc;
  definition: SourceLoc | null;
  body: [number, number] | null;
  access: string | null;
  virtual: boolean;
  pureVirtual: boolean;
  static: boolean;
  const: boolean;
  type: string;
  returnType: string;
  displayName: string;
  offset: number | null;
  size: number | null;
  enumValue: number | null;
  retailAddress: string | null;
  docComment?: string;
  bases: BaseEntry[];
  derived: DerivedEntry[];
  overrides: OverrideEntry[];
  overriddenBy: DerivedEntry[];
  fields: FieldMember[];
  methods: MethodMember[];
  nestedTypes: NestedTypeMember[];
  enumerators: EnumeratorMember[];
  usedBy: UsedByEntry[];
  refCount: number;
  guides: { slug: string; title: string }[];
}

export interface FileOutlineEntry {
  symbolId: string;
  name: string;
  shortName: string;
  kind: string;
  line: number;
  isDefinition: boolean;
}

export interface FileDetail {
  schemaVersion: number;
  path: string;
  module: string;
  subsystem: string;
  lines: number;
  isHeader: boolean;
  isThirdParty: boolean;
  docComment?: string;
  retailOrigin?: string | null;
  includes: string[];
  includedBy: string[];
  outline: FileOutlineEntry[];
  spans: [number, number, number, string][];
  content: string;
}

export interface SearchItem {
  id: string;
  kind: string;
  name: string;
  shortName?: string;
  module: string;
  sub: string;
  target: string;
  retail?: string;
}

export interface RetailFunctionEntry {
  address: number;
  hex: string;
  symbolId: string;
  name: string;
  file: string;
  line: number;
}

export interface RetailIndex {
  totalFunctionsTagged: number;
  bases: Record<string, RetailBaseInfo>;
  byModule: Record<string, RetailFunctionEntry[]>;
}

export interface RetailMatchResult {
  module: string;
  retailBinary: string;
  queryAddress: string;
  offset: string;
  match: RetailFunctionEntry | null;
  delta: number | null;
  matchedBy: 'function_start';
}

export interface IniOccurrence {
  section: string | null;
  sectionInferred?: boolean;
  module: string;
  file: string;
  line: number;
  functionId: string | null;
  functionName: string | null;
  targetMember: string | null;
  parser: string;
}

export interface IniKeyItem {
  id: string;
  kind: 'section' | 'key';
  name: string;
  sections: string[];
  parsers: string[];
  occurrences: IniOccurrence[];
}

export interface IniIndex {
  extracted: boolean;
  disclaimer: string;
  totalOccurrences: number;
  uniqueSections: number;
  uniqueKeys: number;
  items: IniKeyItem[];
}

export interface GuideIndexEntry {
  slug: string;
  title: string;
  summary: string;
  audience: string[];
  pipelineTest: boolean;
  dependsOn: string[];
  symbolCount: number;
  symbols: string[];
}

export interface GuideIndex {
  schemaVersion: number;
  guides: GuideIndexEntry[];
}

export interface GuideMarkdownBlock {
  type: 'markdown';
  content: string;
}

export interface GuideExcerptBlock {
  type: 'excerpt';
  anchor: string;
  symbolId: string | null;
  symbolName: string;
  module: string;
  file: string;
  startLine: number;
  endLine: number;
  code: string;
  caption?: string;
}

export interface GuideMermaidAnchor {
  kind: 'symbol' | 'file';
  target: string;
  name: string;
  module: string;
}

export interface GuideMermaidBlock {
  type: 'mermaid';
  code: string;
  anchors: Record<string, GuideMermaidAnchor>;
}

export interface GuideMediaSymbol {
  symbolId: string;
  name: string;
  module: string;
}

export interface GuideMediaBlock {
  type: 'media';
  mediaKind: 'image' | 'video';
  src: string;
  alt: string;
  caption?: string;
  recipe?: string;
  symbols: GuideMediaSymbol[];
}

export interface GuideFrameSummary {
  drawCount: number;
  stageCount: number;
  width: number;
  height: number;
}

export interface GuideFrameBlock {
  type: 'frame';
  src: string;
  caption?: string;
  recipe?: string;
  initialStage?: string;
  summary: GuideFrameSummary;
}

export interface FrameCaptureMeta {
  scenario: string;
  frameIndex: number;
  width: number;
  height: number;
  thumbWidth: number;
  thumbHeight: number;
  pixelFormat: string;
  final: string;
  assemblyVideo: string | null;
  drawCount: number;
  stageCount: number;
}

export interface FrameStage {
  id: string;
  index: number;
  label: string;
  kind: string;
  reason: string;
  firstDraw: number;
  lastDraw: number;
  image: string;
  dominantCallers: string[];
}

export interface FrameTextureBinding {
  stage: number;
  handle: string;
  width: number;
  height: number;
  format: string;
  name: string | null;
}

export interface FrameTransforms {
  world: number | null;
  view: number | null;
  projection: number | null;
}

export interface FrameStackEntry {
  module: string;
  function: string;
  file: string | null;
  line: number | null;
  symbolId: string | null;
}

export interface FrameDraw {
  n: number;
  stage: string;
  api: string;
  prim: string;
  primCount: number;
  vertexCount: number | null;
  indexCount: number | null;
  fvf: string | null;
  state: Record<string, string | number | boolean>;
  stateDelta: Record<string, string | number | boolean>;
  textures: FrameTextureBinding[];
  transforms: FrameTransforms;
  viewport: number[] | null;
  stack: FrameStackEntry[];
  thumb: string;
  mask: string;
  changedPixels: number;
  bbox: [number, number, number, number] | null;
}

export interface FrameEvent {
  afterDraw: number;
  type: string;
  flags?: string;
  color?: string;
  z?: number;
  value?: unknown;
}

export interface FrameCaptureData {
  schemaVersion: number;
  kind: 'fl-frame-capture';
  capture: FrameCaptureMeta;
  stages: FrameStage[];
  draws: FrameDraw[];
  events: FrameEvent[];
  matrices: number[][];
}

export type GuideBlock =
  | GuideMarkdownBlock
  | GuideExcerptBlock
  | GuideMermaidBlock
  | GuideMediaBlock
  | GuideFrameBlock;

export interface GuideDetail {
  schemaVersion: number;
  slug: string;
  sourcePath: string;
  title: string;
  summary: string;
  audience: string[];
  pipelineTest: boolean;
  dependsOn: string[];
  symbols: { symbolId: string; name: string; module: string; kind: string }[];
  linkedSymbols: string[];
  blocks: GuideBlock[];
}
