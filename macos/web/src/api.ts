import type {
  Annotation,
  AnnotationCreate,
  ApiError,
  Bookmark,
  ImageSaveOptions,
  MediaOverlayPar,
  OcrLine,
  OcrStatus,
  TtsVoice,
  UpdateInfo,
  WordLookupResult,
  CoreEventPayload,
  CoreRect,
  DocInfo,
  PageSize,
  PageState,
  RecentFile,
  RenderedTile,
  SearchHit,
  SessionInfo,
  SessionTab,
  TextGeometry,
  ThemeInfo,
  TocItem,
} from "./types";

interface TauriEvent<T> {
  payload: T;
}

declare global {
  interface Window {
    __TAURI__: {
      core: {
        invoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T>;
      };
      event: {
        listen<T>(name: string, handler: (event: TauriEvent<T>) => void): Promise<() => void>;
      };
    };
  }
}

async function invoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  try {
    return await window.__TAURI__.core.invoke<T>(cmd, args);
  } catch (raw) {
    throw normalizeError(raw);
  }
}

export function normalizeError(raw: unknown): ApiError {
  let value: unknown = raw;
  if (typeof raw === "string" && raw.startsWith("{")) {
    try {
      value = JSON.parse(raw);
    } catch {
      value = raw;
    }
  }
  if (typeof value === "object" && value !== null) {
    const obj = value as Partial<ApiError>;
    if (typeof obj.code === "number" && typeof obj.message === "string") {
      return { code: obj.code, message: obj.message };
    }
  }
  return { code: 7, message: String(raw) };
}

function toBytes(raw: ArrayBuffer | Uint8Array | number[]): Uint8Array {
  if (raw instanceof ArrayBuffer) return new Uint8Array(raw);
  if (raw instanceof Uint8Array) return raw;
  return Uint8Array.from(raw);
}

export function decodeTile(raw: ArrayBuffer | Uint8Array | number[]): RenderedTile {
  const bytes = toBytes(raw);
  if (bytes.length < 16 || bytes[0] !== 0x54 || bytes[1] !== 0x49 || bytes[2] !== 0x4c || bytes[3] !== 0x45) {
    throw { code: 7, message: "无效的渲染数据" } satisfies ApiError;
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const width = view.getInt32(4, true);
  const height = view.getInt32(8, true);
  const stride = view.getInt32(12, true);
  const expected = width * height * 4;
  if (stride !== width * 4 || bytes.length < 16 + expected) {
    throw { code: 7, message: "渲染数据尺寸不匹配" } satisfies ApiError;
  }
  const rgba = new Uint8ClampedArray(expected);
  rgba.set(bytes.subarray(16, 16 + expected));
  return { width, height, rgba };
}

export const api = {
  pickFiles: (multiple = true) => invoke<string[]>("pick_files", { extensions: null, multiple }),
  takePendingFiles: () => invoke<string[]>("take_pending_files"),
  openDocument: (path: string, password?: string) =>
    invoke<DocInfo>("open_document", { path, password: password ?? null }),
  closeDocument: (docId: number) => invoke<void>("close_document", { docId }),
  is_loading: (docId: number) => invoke<boolean>("is_loading", { docId }),
  getPageCount: (docId: number) => invoke<number>("get_page_count", { docId }),
  getPageSize: (docId: number, pageNo: number) => invoke<PageSize>("get_page_size", { docId, pageNo }),
  renderPageTile: async (docId: number, pageNo: number, zoom: number, rotation: number) =>
    decodeTile(await invoke<ArrayBuffer | Uint8Array | number[]>("render_page_tile", { docId, pageNo, zoom, rotation })),
  renderThumbnail: async (docId: number, pageNo: number, maxWidth: number) =>
    decodeTile(await invoke<ArrayBuffer | Uint8Array | number[]>("render_thumbnail", { docId, pageNo, maxWidth })),
  getToc: (docId: number) => invoke<TocItem[]>("get_toc", { docId }),
  getTextGeometry: (docId: number, pageNo: number) =>
    invoke<TextGeometry>("get_text_geometry", { docId, pageNo }),
  getPageLabel: (docId: number, pageNo: number) => invoke<string>("get_page_label", { docId, pageNo }),
  searchAll: (docId: number, query: string, matchCase: boolean, wholeWord = false) =>
    invoke<SearchHit[]>("search_all", { docId, query, matchCase, wholeWord }),
  getBookmarks: (docId: number) => invoke<Bookmark[]>("get_bookmarks", { docId }),
  addBookmark: (docId: number, pageNo: number, name: string) =>
    invoke<void>("add_bookmark", { docId, pageNo, name }),
  deleteBookmark: (docId: number, pageNo: number) => invoke<void>("delete_bookmark", { docId, pageNo }),
  getAnnotations: (docId: number) => invoke<Annotation[]>("get_annotations", { docId }),
  addAnnotation: (docId: number, create: AnnotationCreate) =>
    invoke<number>("add_annotation", {
      docId,
      pageNo: create.pageNo,
      annotType: create.annotType,
      color: create.color ?? null,
      rects: create.rects,
      content: create.content ?? null,
    }),
  updateAnnotation: (docId: number, annotId: number, content: string | null, color?: number) =>
    invoke<void>("update_annotation", { docId, annotId, content, color: color ?? null }),
  deleteAnnotation: (docId: number, annotId: number) =>
    invoke<void>("delete_annotation", { docId, annotId }),
  hasUnsavedAnnotations: (docId: number) => invoke<boolean>("has_unsaved_annotations", { docId }),
  saveAnnotations: (docId: number) => invoke<void>("save_annotations", { docId }),
  ttsStart: (text: string, voice: string, rate: number, preferEdge: boolean) =>
    invoke<void>("tts_start", { text, voice, rate, preferEdge }),
  ttsPause: () => invoke<void>("tts_pause"),
  ttsResume: () => invoke<void>("tts_resume"),
  ttsStop: () => invoke<void>("tts_stop"),
  ttsGetState: () => invoke<number>("tts_get_state"),
  ttsVoices: async (): Promise<TtsVoice[]> => {
    const raw = await invoke<string>("tts_voices");
    try {
      const parsed = JSON.parse(raw) as TtsVoice[];
      return Array.isArray(parsed) ? parsed : [];
    } catch {
      return [];
    }
  },
  getMediaOverlays: (docId: number) => invoke<MediaOverlayPar[]>("get_media_overlays", { docId }),
  mediaOverlayPlay: (docId: number, parIndex: number, rate: number) =>
    invoke<void>("media_overlay_play", { docId, parIndex, rate }),
  mediaOverlayPause: () => invoke<void>("media_overlay_pause"),
  mediaOverlayResume: () => invoke<void>("media_overlay_resume"),
  mediaOverlayStop: () => invoke<void>("media_overlay_stop"),
  mediaOverlayState: () => invoke<number>("media_overlay_state"),
  aiTranslate: (baseUrl: string, apiKey: string, model: string, text: string, targetLang: string) =>
    invoke<string>("ai_translate", { baseUrl, apiKey, model, text, targetLang }),
  aiTestConnection: (baseUrl: string, apiKey: string, model: string) =>
    invoke<string>("ai_test_connection", { baseUrl, apiKey, model }),
  aiGenerateToc: (baseUrl: string, apiKey: string, model: string, pagesText: string) =>
    invoke<string>("ai_generate_toc", { baseUrl, apiKey, model, pagesText }),
  wordLookup: (word: string, endpoint: string | null) =>
    invoke<WordLookupResult>("word_lookup", { word, endpoint }),
  currentAppVersion: () => invoke<string>("current_app_version"),
  checkForUpdate: (feedUrl: string | null) => invoke<UpdateInfo>("check_for_update", { feedUrl }),
  defaultDownloadPath: (filename: string) => invoke<string>("default_download_path", { filename }),
  downloadUpdate: (url: string, destPath: string) => invoke<void>("download_update", { url, destPath }),
  savePageImage: (docId: number, pageNo: number, options: ImageSaveOptions, destPath: string) =>
    invoke<void>("save_page_image", {
      docId,
      pageNo,
      options,
      destPath,
    }),
  getCrashLogs: () => invoke<{ dir: string; names: string[] }>("get_crash_logs"),
  readCrashLog: (name: string) => invoke<string>("read_crash_log", { name }),
  getOcrStatus: () => invoke<OcrStatus>("get_ocr_status"),
  downloadOcrModels: () => invoke<void>("download_ocr_models"),
  ocrPage: (docId: number, pageNo: number, scale: number) =>
    invoke<OcrLine[]>("ocr_page", { docId, pageNo, scale }),
  getSavedState: (docId: number) => invoke<PageState>("get_saved_state", { docId }),
  saveDocState: (docId: number, pageNo: number, zoom: string, rotation: number, scrollX: number, scrollY: number) =>
    invoke<void>("save_doc_state", { docId, pageNo, zoom, rotation, scrollX, scrollY }),
  recentFilesGet: () => invoke<RecentFile[]>("recent_files_get"),
  recentFilesRemove: (path: string) => invoke<void>("recent_files_remove", { path }),
  recentFilesClear: () => invoke<void>("recent_files_clear"),
  sessionGet: () => invoke<SessionInfo>("session_get"),
  saveSession: (tabs: SessionTab[], activeIndex: number) =>
    invoke<void>("save_session", { tabs, activeIndex }),
  settingsSave: () => invoke<void>("settings_save_cmd"),
  settingsGetString: (name: string) => invoke<string>("settings_get_string_cmd", { name }),
  settingsSetString: (name: string, value: string) =>
    invoke<void>("settings_set_string_cmd", { name, value }),
  settingsGetBool: (name: string) => invoke<boolean>("settings_get_bool_cmd", { name }),
  settingsSetBool: (name: string, value: boolean) =>
    invoke<void>("settings_set_bool_cmd", { name, value }),
  settingsGetInt: (name: string) => invoke<number>("settings_get_int_cmd", { name }),
  settingsSetInt: (name: string, value: number) =>
    invoke<void>("settings_set_int_cmd", { name, value }),
  persistWindowBounds: () => invoke<void>("persist_window_bounds"),
  settingsGetRect: (name: string) => invoke<CoreRect>("settings_get_rect_cmd", { name }),
  settingsSetRect: (name: string, x: number, y: number, width: number, height: number) =>
    invoke<void>("settings_set_rect_cmd", { name, x, y, width, height }),
  resolveFont: (name: string) => invoke<string>("resolve_font", { name }),
  themeGet: () => invoke<ThemeInfo>("theme_get"),
  themeSet: (name: string) => invoke<ThemeInfo>("theme_set_cmd", { name }),
  setWindowTitle: (title: string) => invoke<void>("set_window_title", { title }),
  quitApp: () => invoke<void>("quit_app"),
  listenMenuCommand: (handler: (command: string) => void) =>
    window.__TAURI__.event.listen<string>("menu-command", (event) => handler(event.payload)),
  listenOpenFiles: (handler: (files: string[]) => void) =>
    window.__TAURI__.event.listen<string[]>("open-files", (event) => handler(event.payload)),
  listenCoreEvent: (handler: (payload: CoreEventPayload) => void) =>
    window.__TAURI__.event.listen<CoreEventPayload>("core-event", (event) => handler(event.payload)),
};

export function isApiError(error: unknown): error is ApiError {
  return (
    typeof error === "object" &&
    error !== null &&
    typeof (error as Partial<ApiError>).code === "number" &&
    typeof (error as Partial<ApiError>).message === "string"
  );
}

export function errorMessage(error: unknown): string {
  return isApiError(error) ? error.message : String(error);
}
