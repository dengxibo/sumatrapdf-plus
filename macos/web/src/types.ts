export interface ApiError {
  code: number;
  message: string;
}

export interface DocInfo {
  id: number;
  pageCount: number;
  passwordProtected: boolean;
  allowsCopying: boolean;
  title: string;
  author: string;
  subject: string;
  creator: string;
  producer: string;
  filePath: string;
}

export interface CoreRect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface PageSize {
  width: number;
  height: number;
}

export interface TocItem {
  depth: number;
  pageNo: number;
  title: string;
}

export interface CharBox {
  rect: CoreRect;
  byteOffset: number;
  byteLength: number;
}

export interface TextGeometry {
  text: string;
  chars: CharBox[];
}

export interface SearchHit {
  pageNo: number;
  rect: CoreRect;
}

export interface Bookmark {
  pageNo: number;
  name: string;
  pageLabel: string;
}

export interface Annotation {
  id: number;
  pageNo: number;
  annotType: number;
  color: number;
  bounds: CoreRect;
  rects: CoreRect[];
  content: string;
  author: string;
}

export interface AnnotationCreate {
  pageNo: number;
  annotType: number;
  color?: number;
  rects: CoreRect[];
  content?: string;
}

export interface RecentFile {
  path: string;
  pageNo: number;
  zoom: string;
  rotation: number;
  openCount: number;
  isPinned: boolean;
  favoriteCount: number;
}

export interface PageState {
  pageNo: number;
  zoom: string;
  rotation: number;
  scrollX: number;
  scrollY: number;
}

export interface SessionTab {
  path: string;
  pageNo: number;
  zoom: string;
  rotation: number;
}

export interface SessionInfo {
  tabs: SessionTab[];
  activeIndex: number;
}

export interface ThemeInfo {
  name: string;
  isDark: boolean;
  background: number;
  surface: number;
  border: number;
  text: number;
  secondaryText: number;
  accent: number;
  pageBackground: number;
  pageText: number;
}

export interface CoreEventPayload {
  event: number;
  seq: number;
  docId: number;
  path: string;
  arg0: number;
  arg1: number;
}

export interface TtsVoice {
  id: string;
  name: string;
  language: string;
}

export interface UpdateInfo {
  hasUpdate: boolean;
  currentVersion: string;
  latestVersion: string;
  downloadUrl: string;
  notes: string;
  notesZh: string;
}

export interface ImageSaveOptions {
  format: number;
  cropX: number;
  cropY: number;
  cropW: number;
  cropH: number;
  scale: number;
  quality: number;
}

export interface OcrStatus {
  modelsReady: boolean;
  runtimeReady: boolean;
  missingCount: number;
  dir: string;
  missing: string;
  error: string;
}

export interface OcrLine {
  rect: CoreRect;
  text: string;
}

export interface WordLookupResult {
  word: string;
  translation: string;
  entries: Array<{ title: string; explain: string }>;
}

export interface MediaOverlayPar {
  index: number;
  spineIndex: number;
  clipBeginMs: number;
  clipEndMs: number;
  textPath: string;
  textFragment: string;
  audioPath: string;
}

export interface RenderedTile {
  width: number;
  height: number;
  rgba: Uint8ClampedArray;
}

export interface TextSelectionState {
  pageNo: number;
  start: number;
  end: number;
  text: string;
}

export interface PageGeometryCacheEntry {
  geometry: TextGeometry;
  bytes: Uint8Array;
}

export interface SearchState {
  query: string;
  matchCase: boolean;
  hits: SearchHit[];
  index: number;
  seq: number;
  pending: boolean;
}
