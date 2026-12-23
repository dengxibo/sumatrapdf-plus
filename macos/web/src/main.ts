import { api, errorMessage, isApiError } from "./api";
import { buildSelectionText, hitTestChar, inversePoint, selectionLineRects, transformRect } from "./geometry";
import type {
  Annotation,
  Bookmark,
  CharBox,
  CoreRect,
  DocInfo,
  MediaOverlayPar,
  OcrLine,
  PageGeometryCacheEntry,
  PageSize,
  RecentFile,
  SearchHit,
  SessionTab,
  TextGeometry,
  TextSelectionState,
  ThemeInfo,
  TocItem,
  TtsVoice,
} from "./types";

type SidebarView = "toc" | "bookmarks" | "thumbs" | "search" | "annots";
type ZoomMode = "fit-width" | "custom";

interface Layout {
  zoom: number;
  cssW: number;
  cssH: number;
  gap: number;
  pad: number;
  stride: number;
  containerW: number;
  rotated: boolean;
}

interface PageSlot {
  pageNo: number;
  el: HTMLDivElement;
  canvas: HTMLCanvasElement;
  overlay: HTMLDivElement;
  token: number;
  rendered: boolean;
}

interface Tab {
  id: number;
  docId: number;
  path: string;
  title: string;
  meta: DocInfo;
  pageCount: number;
  pageSize: PageSize;
  currentPage: number;
  zoomMode: ZoomMode;
  zoom: number;
  rotation: number;
  layout: Layout;
  toc: TocItem[];
  bookmarks: Bookmark[];
  annotations: Annotation[];
  annotationsDirty: boolean;
  mediaOverlays: MediaOverlayPar[];
  ocrLines: Map<number, OcrLine[]>;
  searchQuery: string;
  searchMatchCase: boolean;
  searchHits: SearchHit[];
  searchIndex: number;
  searchSeq: number;
  searchPending: boolean;
  geometry: Map<number, PageGeometryCacheEntry>;
  geometryPromises: Map<number, Promise<PageGeometryCacheEntry>>;
  pageLabels: Map<number, string>;
  selection: TextSelectionState | null;
  history: number[];
  historyIndex: number;
  sidebarView: SidebarView;
  scrollTop: number;
  loading: boolean;
}

interface AppState {
  tabs: Tab[];
  activeTabId: number | null;
  theme: ThemeInfo;
  sidebarVisible: boolean;
  sidebarView: SidebarView;
  busyCount: number;
}

const defaultTheme: ThemeInfo = {
  name: "Light-Warm",
  isDark: false,
  background: 0xebe6da,
  surface: 0xf5f1e8,
  border: 0xd8d2c4,
  text: 0x333333,
  secondaryText: 0x6b6255,
  accent: 0x0020a0,
  pageBackground: 0xf7f3e8,
  pageText: 0x333333,
};

const PAGE_GAP = 16;
const PAGE_PAD = 16;
const MIN_ZOOM = 0.15;
const MAX_ZOOM = 8;

const ANNOT_TEXT = 0;
const ANNOT_FREETEXT = 2;
const ANNOT_HIGHLIGHT = 8;
const ANNOT_UNDERLINE = 9;
const ANNOT_SQUIGGLY = 10;
const ANNOT_STRIKEOUT = 11;
const ANNOT_COLOR_UNSET = 0xffffffff;

function annotTypeName(type: number): string {
  switch (type) {
    case ANNOT_TEXT:
      return "批注";
    case ANNOT_FREETEXT:
      return "文本框";
    case ANNOT_HIGHLIGHT:
      return "高亮";
    case ANNOT_UNDERLINE:
      return "下划线";
    case ANNOT_SQUIGGLY:
      return "波浪线";
    case ANNOT_STRIKEOUT:
      return "删除线";
    default:
      return "标注";
  }
}

function annotColorHex(color: number): string {
  if (color === ANNOT_COLOR_UNSET) return hex(state.theme.accent);
  return `#${(color & 0xffffff).toString(16).padStart(6, "0")}`;
}

const state: AppState = {
  tabs: [],
  activeTabId: null,
  theme: defaultTheme,
  sidebarVisible: true,
  sidebarView: "toc",
  busyCount: 0,
};

let nextTabId = 1;
let activeSlots = new Map<number, PageSlot>();
let renderRaf = 0;
let persistTimer = 0;
let resizeTimer = 0;
let toastTimer = 0;
let thumbObserver: IntersectionObserver | null = null;
let dragging: { tabId: number; pageNo: number; anchor: number } | null = null;
let searchTimers = new Map<number, number>();
let thumbnailsRendering = false;
let searchInputEl: HTMLInputElement | null = null;
let searchCaseEl: HTMLInputElement | null = null;
let searchResultsEl: HTMLDivElement | null = null;
let searchStatusEl: HTMLSpanElement | null = null;
let composingSearch = false;

const $ = <T extends HTMLElement>(id: string): T => {
  const el = document.getElementById(id);
  if (!el) throw new Error(`missing element #${id}`);
  return el as T;
};

const topbarTabs = $("tabs");
const viewer = $<HTMLElement>("viewer");
const pagesEl = $<HTMLDivElement>("pages");
const docEmptyEl = $<HTMLDivElement>("doc-empty");
const welcomeEl = $<HTMLDivElement>("welcome");
const sidebarEl = $<HTMLElement>("sidebar");
const sidebarContent = $<HTMLDivElement>("sidebar-content");
const statusDoc = $<HTMLSpanElement>("status-doc");
const statusPage = $<HTMLSpanElement>("status-page");
const statusLoading = $<HTMLSpanElement>("status-loading");
const findbar = $<HTMLElement>("findbar");
const findInput = $<HTMLInputElement>("find-input");
const findCase = $<HTMLInputElement>("find-case");
const findCount = $<HTMLSpanElement>("find-count");
const ttsbar = $<HTMLElement>("ttsbar");
const ttsStatus = $<HTMLSpanElement>("tts-status");
const ttsStartBtn = $<HTMLButtonElement>("tts-start");
const ttsPauseBtn = $<HTMLButtonElement>("tts-pause");
const ttsStopBtn = $<HTMLButtonElement>("tts-stop");
const ttsCloseBtn = $<HTMLButtonElement>("tts-close");
const ttsEdgeCheck = $<HTMLInputElement>("tts-edge");
const ttsVoiceSelect = $<HTMLSelectElement>("tts-voice");
const ttsRateSelect = $<HTMLSelectElement>("tts-rate");
const mediaInfo = $<HTMLSpanElement>("media-info");
const mediaPlayBtn = $<HTMLButtonElement>("media-play");
const mediaPauseBtn = $<HTMLButtonElement>("media-pause");
const mediaStopBtn = $<HTMLButtonElement>("media-stop");
const contextMenu = $<HTMLDivElement>("context-menu");
const modalRoot = $<HTMLDivElement>("modal-root");
const toastEl = $<HTMLDivElement>("toast");
const themeBtn = $<HTMLButtonElement>("theme-btn");
const navBack = $<HTMLButtonElement>("nav-back");
const navForward = $<HTMLButtonElement>("nav-forward");
const zoomLabel = $<HTMLButtonElement>("zoom-fit");

function activeTab(): Tab | undefined {
  if (state.activeTabId == null) return undefined;
  return state.tabs.find((t) => t.id === state.activeTabId);
}

function hex(color: number): string {
  return `#${color.toString(16).padStart(6, "0")}`;
}

function basename(path: string): string {
  const parts = path.split(/[\\/]/);
  return parts[parts.length - 1] || path;
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function showToast(message: string): void {
  toastEl.textContent = message;
  toastEl.hidden = false;
  window.clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => {
    toastEl.hidden = true;
  }, 2400);
}

function applyTheme(theme: ThemeInfo): void {
  state.theme = theme;
  const root = document.documentElement.style;
  root.setProperty("--color-bg", hex(theme.background));
  root.setProperty("--color-surface", hex(theme.surface));
  root.setProperty("--color-border", hex(theme.border));
  root.setProperty("--color-text", hex(theme.text));
  root.setProperty("--color-text-secondary", hex(theme.secondaryText));
  root.setProperty("--color-accent", hex(theme.accent));
  root.setProperty("--color-page-bg", hex(theme.pageBackground));
  document.documentElement.style.colorScheme = theme.isDark ? "dark" : "light";
  document.documentElement.dataset.theme = theme.isDark ? "dark" : "light";
  themeBtn.title = `当前主题：${theme.name}`;
  themeBtn.setAttribute("aria-label", `当前主题 ${theme.name}，点击切换深色或浅色`);
}

function computeLayout(tab: Tab): Layout {
  const rotated = tab.rotation % 180 !== 0;
  const rotatedW = rotated ? tab.pageSize.height : tab.pageSize.width;
  const rotatedH = rotated ? tab.pageSize.width : tab.pageSize.height;
  let zoom = tab.zoom;
  if (tab.zoomMode === "fit-width") {
    const available = Math.max(160, viewer.clientWidth - PAGE_PAD * 2);
    zoom = Math.max(MIN_ZOOM, Math.min(MAX_ZOOM, available / Math.max(1, rotatedW)));
  }
  const cssW = Math.max(1, rotatedW * zoom);
  const cssH = Math.max(1, rotatedH * zoom);
  const stride = cssH + PAGE_GAP;
  const containerW = Math.max(viewer.clientWidth, cssW + PAGE_PAD * 2);
  return {
    zoom,
    cssW,
    cssH,
    gap: PAGE_GAP,
    pad: PAGE_PAD,
    stride,
    containerW,
    rotated,
  };
}

function persistZoomString(tab: Tab): string {
  if (tab.zoomMode === "fit-width") return "fit width";
  return `${Math.round(tab.zoom * 100)}%`;
}

function parseSavedZoom(tab: Tab, zoomStr: string): void {
  const s = zoomStr.trim().toLowerCase();
  if (s.endsWith("%")) {
    const value = parseFloat(s.slice(0, -1));
    if (Number.isFinite(value) && value > 0) {
      tab.zoomMode = "custom";
      tab.zoom = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, value / 100));
      return;
    }
  }
  tab.zoomMode = "fit-width";
  tab.zoom = 1;
}

function clearActivePages(): void {
  for (const slot of activeSlots.values()) {
    slot.token++;
  }
  activeSlots.clear();
  pagesEl.replaceChildren();
}

function updateStatus(): void {
  const tab = activeTab();
  if (!tab) {
    statusDoc.textContent = "就绪";
    statusPage.textContent = "第 0 / 0 页";
    zoomLabel.textContent = "适合宽度";
    navBack.disabled = true;
    navForward.disabled = true;
    statusLoading.hidden = state.busyCount <= 0;
    return;
  }
  const title = tab.title || basename(tab.path);
  statusDoc.textContent = state.busyCount > 0 ? "正在打开…" : title;
  statusLoading.hidden = !(tab.loading || state.busyCount > 0);
  statusPage.textContent = `第 ${tab.currentPage} / ${tab.pageCount} 页`;
  zoomLabel.textContent = tab.zoomMode === "fit-width" ? "适合宽度" : `${Math.round(tab.zoom * 100)}%`;
  navBack.disabled = tab.historyIndex <= 0;
  navForward.disabled = tab.historyIndex >= tab.history.length - 1;
}

function renderTabs(): void {
  topbarTabs.replaceChildren();
  for (const tab of state.tabs) {
    const tabEl = document.createElement("div");
    tabEl.className = "tab";
    tabEl.setAttribute("role", "tab");
    tabEl.setAttribute("aria-selected", tab.id === state.activeTabId ? "true" : "false");
    tabEl.tabIndex = tab.id === state.activeTabId ? 0 : -1;
    tabEl.title = tab.path;
    tabEl.addEventListener("click", () => selectTab(tab.id));
    tabEl.addEventListener("keydown", (ev) => {
      if (ev.key === "Enter" || ev.key === " ") {
        ev.preventDefault();
        selectTab(tab.id);
      }
    });
    const title = document.createElement("span");
    title.className = "tab-title";
    title.textContent = tab.title || basename(tab.path);
    const closeBtn = document.createElement("button");
    closeBtn.className = "tab-close";
    closeBtn.type = "button";
    closeBtn.setAttribute("aria-label", `关闭 ${tab.title || basename(tab.path)}`);
    closeBtn.textContent = "×";
    closeBtn.addEventListener("click", (ev) => {
      ev.stopPropagation();
      void closeTab(tab.id);
    });
    tabEl.append(title, closeBtn);
    topbarTabs.appendChild(tabEl);
  }
}

async function refreshRecent(): Promise<void> {
  const listEl = $<HTMLDivElement>("recent-list");
  listEl.replaceChildren();
  let files: RecentFile[] = [];
  try {
    files = await api.recentFilesGet();
  } catch (err) {
    listEl.textContent = `读取最近文件失败：${errorMessage(err)}`;
    return;
  }
  if (files.length === 0) {
    const empty = document.createElement("p");
    empty.className = "sidebar-hint";
    empty.textContent = "还没有阅读记录。";
    listEl.appendChild(empty);
    return;
  }
  for (const file of files) {
    const row = document.createElement("div");
    row.className = "recent-row";
    const openBtn = document.createElement("button");
    openBtn.type = "button";
    openBtn.className = "recent-open";
    openBtn.title = file.path;
    const name = document.createElement("div");
    name.textContent = basename(file.path);
    const meta = document.createElement("div");
    meta.className = "recent-meta";
    meta.textContent = `第 ${file.pageNo || 1} 页` + (file.favoriteCount > 0 ? ` · ${file.favoriteCount} 个书签` : "");
    openBtn.append(name, meta);
    openBtn.addEventListener("click", () => void openPaths([file.path]));
    const removeBtn = document.createElement("button");
    removeBtn.type = "button";
    removeBtn.className = "bookmark-del";
    removeBtn.setAttribute("aria-label", `从最近文件移除 ${basename(file.path)}`);
    removeBtn.textContent = "×";
    removeBtn.addEventListener("click", async () => {
      try {
        await api.recentFilesRemove(file.path);
        await refreshRecent();
      } catch (err) {
        showToast(`移除失败：${errorMessage(err)}`);
      }
    });
    row.append(openBtn, removeBtn);
    listEl.appendChild(row);
  }
}

function showWelcome(): void {
  welcomeEl.hidden = false;
  pagesEl.hidden = true;
  docEmptyEl.hidden = true;
  clearActivePages();
  void refreshRecent();
  updateStatus();
}

function renderSidebarTabs(): void {
  sidebarEl.classList.toggle("hidden", !state.sidebarVisible);
  const buttons = document.querySelectorAll<HTMLButtonElement>(".sidebar-tab");
  buttons.forEach((btn) => {
    const view = btn.dataset.view as SidebarView;
    btn.setAttribute("aria-selected", view === state.sidebarView ? "true" : "false");
  });
}

function renderSidebar(): void {
  renderSidebarTabs();
  disconnectThumbs();
  searchInputEl = null;
  searchCaseEl = null;
  searchResultsEl = null;
  searchStatusEl = null;
  sidebarContent.replaceChildren();
  const tab = activeTab();
  if (!tab) {
    const p = document.createElement("p");
    p.className = "sidebar-empty";
    p.textContent = "打开文档后可在此浏览目录、书签、缩略图和搜索结果。";
    sidebarContent.appendChild(p);
    return;
  }
  tab.sidebarView = state.sidebarView;
  if (state.sidebarView === "toc") renderTocPanel(tab);
  else if (state.sidebarView === "bookmarks") renderBookmarksPanel(tab);
  else if (state.sidebarView === "thumbs") renderThumbsPanel(tab);
  else if (state.sidebarView === "annots") renderAnnotationsPanel(tab);
  else renderSearchPanel(tab);
}

function renderAnnotationsPanel(tab: Tab): void {
  const toolbar = document.createElement("div");
  toolbar.className = "bm-toolbar";
  const saveBtn = document.createElement("button");
  saveBtn.type = "button";
  saveBtn.className = "btn";
  saveBtn.textContent = tab.annotationsDirty ? "保存标注" : "已保存";
  saveBtn.disabled = !tab.annotationsDirty;
  saveBtn.addEventListener("click", () => void saveAnnotationsForTab(tab));
  const addBtn = document.createElement("button");
  addBtn.type = "button";
  addBtn.className = "btn";
  addBtn.textContent = "添加批注";
  addBtn.addEventListener("click", () => void addNoteAnnotation());
  toolbar.append(saveBtn, addBtn);
  sidebarContent.appendChild(toolbar);
  if (tab.annotations.length === 0) {
    const p = document.createElement("p");
    p.className = "sidebar-empty";
    p.textContent = "还没有标注。选中文本后右键可以高亮、加下划线或删除线。";
    sidebarContent.appendChild(p);
    return;
  }
  const list = document.createElement("div");
  list.className = "toc-list";
  const sorted = [...tab.annotations].sort((a, b) => a.pageNo - b.pageNo || a.id - b.id);
  for (const annot of sorted) {
    const row = document.createElement("div");
    row.className = "bookmark-row";
    const open = document.createElement("button");
    open.type = "button";
    open.className = "bookmark-open";
    const excerpt = annot.content ? annot.content.replace(/\s+/g, " ").slice(0, 36) : "（无内容）";
    open.textContent = `${annotTypeName(annot.annotType)} · 第 ${annot.pageNo} 页 · ${excerpt}`;
    open.title = open.textContent;
    open.addEventListener("click", () => navigateToPage(tab, annot.pageNo, true));
    const edit = document.createElement("button");
    edit.type = "button";
    edit.className = "bookmark-del";
    edit.textContent = "改";
    edit.setAttribute("aria-label", "编辑标注意见");
    edit.title = "编辑内容";
    edit.addEventListener("click", () => void editAnnotation(tab, annot));
    const del = document.createElement("button");
    del.type = "button";
    del.className = "bookmark-del";
    del.textContent = "×";
    del.setAttribute("aria-label", "删除标注");
    del.title = "删除标注";
    del.addEventListener("click", () => void deleteAnnotation(tab, annot));
    row.append(open, edit, del);
    list.appendChild(row);
  }
  sidebarContent.appendChild(list);
}

async function loadAnnotations(tab: Tab): Promise<void> {
  try {
    tab.annotations = await api.getAnnotations(tab.docId);
  } catch {
    tab.annotations = [];
  }
}

async function reloadAnnotations(tab: Tab): Promise<void> {
  await loadAnnotations(tab);
  refreshOverlaysForTab(tab);
  if (activeTab()?.id === tab.id && state.sidebarView === "annots") renderSidebar();
}

async function saveAnnotationsForTab(tab: Tab): Promise<void> {
  try {
    await api.saveAnnotations(tab.docId);
    tab.annotationsDirty = false;
    tab.geometry.clear();
    tab.geometryPromises.clear();
    await loadAnnotations(tab);
    refreshLayout(true);
    renderSidebar();
    showToast("标注已保存到文档");
  } catch (err) {
    showToast(`保存标注失败：${errorMessage(err)}`);
  }
}

async function deleteAnnotation(tab: Tab, annot: Annotation): Promise<void> {
  try {
    await api.deleteAnnotation(tab.docId, annot.id);
    tab.annotationsDirty = true;
    await reloadAnnotations(tab);
    showToast("已删除标注");
  } catch (err) {
    showToast(`删除标注失败：${errorMessage(err)}`);
  }
}

async function editAnnotation(tab: Tab, annot: Annotation): Promise<void> {
  const text = await withTextPrompt("编辑标注意见", annot.content, "输入批注或笔记内容");
  if (text == null) return;
  try {
    await api.updateAnnotation(tab.docId, annot.id, text);
    tab.annotationsDirty = true;
    await reloadAnnotations(tab);
    showToast("已更新标注意见");
  } catch (err) {
    showToast(`更新标注失败：${errorMessage(err)}`);
  }
}

function withTextPrompt(titleText: string, initial: string, placeholder: string): Promise<string | null> {
  return new Promise((resolve) => {
    const backdrop = document.createElement("div");
    backdrop.className = "modal-backdrop";
    const modal = document.createElement("form");
    modal.className = "modal";
    modal.setAttribute("role", "dialog");
    modal.setAttribute("aria-modal", "true");
    const title = document.createElement("h2");
    title.textContent = titleText;
    const input = document.createElement("textarea");
    input.className = "input annot-input";
    input.placeholder = placeholder;
    input.value = initial;
    input.rows = 4;
    const actions = document.createElement("div");
    actions.className = "modal-actions";
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.className = "btn";
    cancel.textContent = "取消";
    const ok = document.createElement("button");
    ok.type = "submit";
    ok.className = "btn primary";
    ok.textContent = "确定";
    actions.append(cancel, ok);
    modal.append(title, input, actions);
    backdrop.appendChild(modal);
    modalRoot.appendChild(backdrop);
    const close = (value: string | null) => {
      backdrop.remove();
      resolve(value);
    };
    cancel.addEventListener("click", () => close(null));
    modal.addEventListener("submit", (ev) => {
      ev.preventDefault();
      close(input.value);
    });
    input.focus();
    input.select();
  });
}

async function createMarkupAnnotation(type: number): Promise<void> {
  const tab = activeTab();
  if (!tab) return;
  const sel = tab.selection;
  if (!sel || sel.pageNo < 1 || sel.end < sel.start) {
    showToast("请先选择要标注的文本");
    return;
  }
  const entry = geometryEntry(tab, sel.pageNo) || (await ensureGeometry(tab, sel.pageNo));
  const rects = selectionLineRects(entry.geometry.chars, sel.start, sel.end);
  if (rects.length === 0) {
    showToast("所选文本没有可标注的位置");
    return;
  }
  try {
    await api.addAnnotation(tab.docId, {
      pageNo: sel.pageNo,
      annotType: type,
      rects,
      content: sel.text.slice(0, 2000),
    });
    tab.annotationsDirty = true;
    await reloadAnnotations(tab);
    showToast(`已添加${annotTypeName(type)}`);
  } catch (err) {
    showToast(`添加标注失败：${errorMessage(err)}`);
  }
}

async function addNoteAnnotation(): Promise<void> {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) return;
  let x = tab.pageSize.width / 2;
  let y = 48;
  if (tab.selection?.pageNo === tab.currentPage) {
    const slot = activeSlots.get(tab.currentPage);
    const sel = tab.selection;
    if (slot) {
      const entry = geometryEntry(tab, tab.currentPage);
      if (entry && entry.geometry.chars[sel.start]) {
        const r = entry.geometry.chars[sel.start].rect;
        x = r.x + r.width + 10;
        y = r.y;
      }
    }
  }
  try {
    await api.addAnnotation(tab.docId, {
      pageNo: tab.currentPage,
      annotType: ANNOT_TEXT,
      rects: [{ x: x - 9, y: y - 9, width: 18, height: 18 }],
      content: tab.selection?.text?.slice(0, 2000) || "",
    });
    tab.annotationsDirty = true;
    await reloadAnnotations(tab);
    showToast("已添加批注");
  } catch (err) {
    showToast(`添加批注失败：${errorMessage(err)}`);
  }
}

function renderTocPanel(tab: Tab): void {
  if (tab.toc.length === 0) {
    const p = document.createElement("p");
    p.className = "sidebar-empty";
    p.textContent = "此文档没有目录。";
    sidebarContent.appendChild(p);
    return;
  }
  const list = document.createElement("div");
  list.className = "toc-list";
  for (const item of tab.toc) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "toc-item";
    btn.style.paddingLeft = `${6 + Math.max(0, item.depth) * 12}px`;
    btn.textContent = item.title || `第 ${item.pageNo} 页`;
    btn.title = item.title;
    btn.addEventListener("click", () => navigateToPage(tab, item.pageNo, true));
    list.appendChild(btn);
  }
  sidebarContent.appendChild(list);
}

function renderBookmarksPanel(tab: Tab): void {
  const toolbar = document.createElement("div");
  toolbar.className = "bm-toolbar";
  const addBtn = document.createElement("button");
  addBtn.type = "button";
  addBtn.className = "btn";
  addBtn.textContent = "添加当前页书签";
  addBtn.addEventListener("click", () => void addBookmarkForCurrentPage());
  toolbar.appendChild(addBtn);
  sidebarContent.appendChild(toolbar);
  if (tab.bookmarks.length === 0) {
    const p = document.createElement("p");
    p.className = "sidebar-empty";
    p.textContent = "还没有书签。";
    sidebarContent.appendChild(p);
    return;
  }
  const list = document.createElement("div");
  list.className = "toc-list";
  const sorted = [...tab.bookmarks].sort((a, b) => a.pageNo - b.pageNo);
  for (const bm of sorted) {
    const row = document.createElement("div");
    row.className = "bookmark-row";
    const open = document.createElement("button");
    open.type = "button";
    open.className = "bookmark-open";
    open.textContent = `${bm.name || "未命名书签"} · ${bm.pageLabel || `第 ${bm.pageNo} 页`}`;
    open.title = open.textContent;
    open.addEventListener("click", () => navigateToPage(tab, bm.pageNo, true));
    const del = document.createElement("button");
    del.type = "button";
    del.className = "bookmark-del";
    del.textContent = "×";
    del.setAttribute("aria-label", `删除书签 ${bm.name}`);
    del.addEventListener("click", async () => {
      try {
        await api.deleteBookmark(tab.docId, bm.pageNo);
        await reloadBookmarks(tab);
        showToast("已删除书签");
      } catch (err) {
        showToast(`删除失败：${errorMessage(err)}`);
      }
    });
    row.append(open, del);
    list.appendChild(row);
  }
  sidebarContent.appendChild(list);
}

function disconnectThumbs(): void {
  if (thumbObserver) {
    thumbObserver.disconnect();
    thumbObserver = null;
  }
  thumbnailsRendering = false;
}

function renderThumbsPanel(tab: Tab): void {
  if (tab.pageCount <= 0) {
    const p = document.createElement("p");
    p.className = "sidebar-empty";
    p.textContent = "文档没有页面。";
    sidebarContent.appendChild(p);
    return;
  }
  const list = document.createElement("div");
  list.className = "thumb-list";
  sidebarContent.appendChild(list);
  const docId = tab.docId;
  const pages = tab.pageCount;
  if (pages > 2000) {
    const note = document.createElement("p");
    note.className = "sidebar-hint";
    note.textContent = "页数较多，仅显示前 2000 页缩略图。";
    list.appendChild(note);
  }
  const count = Math.min(pages, 2000);
  thumbObserver = new IntersectionObserver(
    (entries) => {
      for (const entry of entries) {
        if (!entry.isIntersecting) continue;
        const el = entry.target as HTMLButtonElement;
        const pageNo = Number(el.dataset.page);
        thumbObserver?.unobserve(el);
        if (!Number.isFinite(pageNo)) continue;
        thumbnailsRendering = true;
        api
          .renderThumbnail(docId, pageNo, 120)
          .then((tile) => {
            if (el.dataset.rendered === "1") return;
            const canvas = el.querySelector("canvas");
            if (!canvas) return;
            canvas.width = tile.width;
            canvas.height = tile.height;
            const ctx = canvas.getContext("2d");
            if (!ctx) return;
            ctx.putImageData(new ImageData(tile.rgba, tile.width, tile.height), 0, 0);
            el.dataset.rendered = "1";
          })
          .catch(() => {
            const canvas = el.querySelector("canvas");
            if (canvas) canvas.style.visibility = "hidden";
          })
          .finally(() => {
            thumbnailsRendering = false;
          });
      }
    },
    { root: sidebarContent, rootMargin: "120px 0px" },
  );
  for (let pageNo = 1; pageNo <= count; pageNo++) {
    const item = document.createElement("button");
    item.type = "button";
    item.className = "thumb";
    item.dataset.page = String(pageNo);
    item.setAttribute("aria-label", `跳转到第 ${pageNo} 页`);
    const canvas = document.createElement("canvas");
    const label = document.createElement("span");
    label.className = "thumb-label";
    label.textContent = String(pageNo);
    item.append(canvas, label);
    item.addEventListener("click", () => navigateToPage(tab, pageNo, true));
    list.appendChild(item);
    thumbObserver.observe(item);
  }
}

function renderSearchPanel(tab: Tab): void {
  const panel = document.createElement("div");
  panel.className = "search-panel";
  const row = document.createElement("div");
  row.className = "search-row";
  const input = document.createElement("input");
  input.className = "input";
  input.type = "search";
  input.placeholder = "搜索文档…";
  input.value = tab.searchQuery;
  input.setAttribute("aria-label", "搜索文档");
  input.autocomplete = "off";
  const caseLabel = document.createElement("label");
  caseLabel.className = "check";
  const caseBox = document.createElement("input");
  caseBox.type = "checkbox";
  caseBox.checked = tab.searchMatchCase;
  caseLabel.append(caseBox, document.createTextNode("区分大小写"));
  row.append(input, caseLabel);
  const status = document.createElement("p");
  status.className = "sidebar-hint";
  const results = document.createElement("div");
  results.className = "search-results";
  panel.append(row, status, results);
  sidebarContent.appendChild(panel);
  searchInputEl = input;
  searchCaseEl = caseBox;
  searchResultsEl = results;
  searchStatusEl = status;

  input.addEventListener("compositionstart", () => {
    composingSearch = true;
  });
  input.addEventListener("compositionend", () => {
    composingSearch = false;
    void applySearchInput(tab, input.value, caseBox.checked);
  });
  input.addEventListener("input", () => {
    if (composingSearch) return;
    void applySearchInput(tab, input.value, caseBox.checked);
  });
  input.addEventListener("keydown", (ev) => {
    if (ev.key === "Enter" && !ev.isComposing) {
      ev.preventDefault();
      gotoSearchHit(tab, ev.shiftKey ? -1 : 1);
    }
  });
  caseBox.addEventListener("change", () => void applySearchInput(tab, input.value, caseBox.checked));
  updateSearchResults(tab);
}

function updateSearchResults(tab: Tab): void {
  if (searchStatusEl) {
    if (tab.searchPending) searchStatusEl.textContent = "搜索中…";
    else if (tab.searchQuery && tab.searchHits.length === 0) searchStatusEl.textContent = "没有找到匹配项";
    else if (tab.searchHits.length > 0) {
      searchStatusEl.textContent = `共 ${tab.searchHits.length} 处匹配` + (tab.searchHits.length >= 2000 ? "（已截断）" : "");
    } else searchStatusEl.textContent = "";
  }
  if (searchResultsEl) {
    searchResultsEl.replaceChildren();
    const max = Math.min(tab.searchHits.length, 300);
    for (let i = 0; i < max; i++) {
      const hit = tab.searchHits[i];
      const row = document.createElement("div");
      row.className = "list-row";
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "hit-open";
      btn.setAttribute("aria-current", i === tab.searchIndex ? "true" : "false");
      btn.textContent = `第 ${hit.pageNo} 页 · 第 ${i + 1} 处`;
      btn.addEventListener("click", () => gotoSearchHit(tab, i - tab.searchIndex));
      row.appendChild(btn);
      searchResultsEl.appendChild(row);
    }
  }
  if (findInput && findInput.value !== tab.searchQuery) findInput.value = tab.searchQuery;
  if (findCase) findCase.checked = tab.searchMatchCase;
  if (tab.searchPending) findCount.textContent = "搜索中…";
  else if (!tab.searchQuery) findCount.textContent = "";
  else if (tab.searchHits.length === 0) findCount.textContent = "无结果";
  else findCount.textContent = `${tab.searchIndex >= 0 ? tab.searchIndex + 1 : 0} / ${tab.searchHits.length}`;
  if (searchCaseEl) searchCaseEl.checked = tab.searchMatchCase;
}

async function applySearchInput(tab: Tab, query: string, matchCase: boolean): Promise<void> {
  if (tab.searchQuery === query && tab.searchMatchCase === matchCase) return;
  tab.searchQuery = query;
  tab.searchMatchCase = matchCase;
  if (findInput && findInput !== document.activeElement) findInput.value = query;
  if (searchInputEl && searchInputEl !== document.activeElement) searchInputEl.value = query;
  if (findCase) findCase.checked = matchCase;
  if (searchCaseEl) searchCaseEl.checked = matchCase;
  scheduleSearch(tab);
}

function scheduleSearch(tab: Tab): void {
  const old = searchTimers.get(tab.id);
  if (old) window.clearTimeout(old);
  if (!tab.searchQuery.trim()) {
    tab.searchSeq++;
    tab.searchHits = [];
    tab.searchIndex = -1;
    tab.searchPending = false;
    clearSearchOverlays(tab);
    updateSearchResults(tab);
    return;
  }
  tab.searchPending = true;
  updateSearchResults(tab);
  const timer = window.setTimeout(() => void runSearch(tab), 220);
  searchTimers.set(tab.id, timer);
}

async function runSearch(tab: Tab): Promise<void> {
  const seq = ++tab.searchSeq;
  const query = tab.searchQuery;
  if (!query.trim()) {
    tab.searchPending = false;
    updateSearchResults(tab);
    return;
  }
  tab.searchPending = true;
  updateSearchResults(tab);
  try {
    const hits = await api.searchAll(tab.docId, query, tab.searchMatchCase, false);
    if (seq !== tab.searchSeq || !state.tabs.some((t) => t.id === tab.id)) return;
    tab.searchHits = hits;
    tab.searchIndex = hits.length > 0 ? 0 : -1;
    tab.searchPending = false;
    clearSearchOverlays(tab);
    updateSearchResults(tab);
    if (hits.length > 0) {
      navigateToPage(tab, hits[0].pageNo, true, false);
      refreshOverlaysForTab(tab);
    }
  } catch (err) {
    if (seq !== tab.searchSeq) return;
    tab.searchPending = false;
    tab.searchHits = [];
    tab.searchIndex = -1;
    updateSearchResults(tab);
    showToast(`搜索失败：${errorMessage(err)}`);
  }
}

function clearSearchOverlays(tab: Tab): void {
  if (activeSlots.size === 0) return;
  for (const slot of activeSlots.values()) {
    updateOverlays(tab, slot);
  }
}

function refreshOverlaysForTab(tab: Tab): void {
  for (const slot of activeSlots.values()) {
    updateOverlays(tab, slot);
  }
}

function gotoSearchHit(tab: Tab, delta: number): void {
  const hits = tab.searchHits;
  if (hits.length === 0) {
    if (tab.searchQuery) showToast("没有找到匹配项");
    return;
  }
  let idx = tab.searchIndex;
  if (idx < 0) idx = delta >= 0 ? 0 : hits.length - 1;
  else idx = (idx + delta + hits.length) % hits.length;
  tab.searchIndex = idx;
  updateSearchResults(tab);
  navigateToPage(tab, hits[idx].pageNo, true, false);
  refreshOverlaysForTab(tab);
}

function pushHistory(tab: Tab, page: number): void {
  if (tab.historyIndex >= 0 && tab.history[tab.historyIndex] === page) return;
  tab.history = tab.history.slice(0, tab.historyIndex + 1);
  tab.history.push(page);
  tab.historyIndex = tab.history.length - 1;
}

function navigateToPage(tab: Tab, pageNo: number, push: boolean, scroll = true): void {
  if (tab.id !== state.activeTabId) return;
  const clamped = Math.max(1, Math.min(Math.max(1, tab.pageCount), pageNo));
  if (push) pushHistory(tab, clamped);
  tab.currentPage = clamped;
  if (scroll) {
    const layout = computeLayout(tab);
    tab.layout = layout;
    const top = layout.pad + (clamped - 1) * layout.stride;
    viewer.scrollTop = Math.max(0, top);
    renderVisible();
  }
  updateStatus();
  updateOverlaysForSelection(tab);
  schedulePersist();
}

function updateOverlaysForSelection(tab: Tab): void {
  const slot = activeSlots.get(tab.currentPage);
  if (slot) updateOverlays(tab, slot);
}

function geometryEntry(tab: Tab, pageNo: number): PageGeometryCacheEntry | undefined {
  return tab.geometry.get(pageNo);
}

function ensureGeometry(tab: Tab, pageNo: number): Promise<PageGeometryCacheEntry> {
  const cached = tab.geometry.get(pageNo);
  if (cached) return Promise.resolve(cached);
  const pending = tab.geometryPromises.get(pageNo);
  if (pending) return pending;
  const promise = api
    .getTextGeometry(tab.docId, pageNo)
    .then((geometry) => {
      const bytes = new TextEncoder().encode(geometry.text);
      const entry: PageGeometryCacheEntry = { geometry, bytes };
      if (state.tabs.some((t) => t.id === tab.id)) {
        tab.geometry.set(pageNo, entry);
      }
      tab.geometryPromises.delete(pageNo);
      return entry;
    })
    .catch((err) => {
      tab.geometryPromises.delete(pageNo);
      throw err;
    });
  tab.geometryPromises.set(pageNo, promise);
  return promise;
}

function selectionForRange(tab: Tab, entry: PageGeometryCacheEntry, start: number, end: number): TextSelectionState {
  const lo = Math.max(0, Math.min(start, end));
  const hi = Math.min(entry.geometry.chars.length - 1, Math.max(start, end));
  return {
    pageNo: 0,
    start: lo,
    end: hi,
    text: hi >= lo ? buildSelectionText(entry, lo, hi) : "",
  };
}

function selectAllCurrentPage(): void {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) return;
  void (async () => {
    try {
      const entry = await ensureGeometry(tab, tab.currentPage);
      const chars = entry.geometry.chars;
      if (chars.length === 0) {
        showToast("本页没有可选择的文本");
        return;
      }
      const sel = selectionForRange(tab, entry, 0, chars.length - 1);
      sel.pageNo = tab.currentPage;
      tab.selection = sel;
      updateOverlaysForSelection(tab);
      updateStatus();
    } catch (err) {
      showToast(`读取文本失败：${errorMessage(err)}`);
    }
  })();
}

async function copySelection(): Promise<void> {
  const tab = activeTab();
  if (!tab || !tab.selection || !tab.selection.text) {
    showToast("没有选中的文本");
    return;
  }
  if (!tab.meta.allowsCopying) {
    showToast("文档禁止复制文本");
    return;
  }
  const text = tab.selection.text;
  try {
    await navigator.clipboard.writeText(text);
  } catch {
    const ta = document.createElement("textarea");
    ta.value = text;
    ta.style.position = "fixed";
    ta.style.opacity = "0";
    document.body.appendChild(ta);
    ta.select();
    document.execCommand("copy");
    ta.remove();
  }
  showToast("已复制");
}

function drawOverlayRect(overlay: HTMLDivElement, tab: Tab, rect: CoreRect, className: string): HTMLDivElement | null {
  const layout = tab.layout;
  const t = transformRect(tab.rotation, tab.pageSize.width, tab.pageSize.height, rect, layout.zoom);
  if (t.width <= 0 || t.height <= 0) return null;
  const div = document.createElement("div");
  div.className = `overlay-rect ${className}`;
  div.style.left = `${t.x}px`;
  div.style.top = `${t.y}px`;
  div.style.width = `${t.width}px`;
  div.style.height = `${t.height}px`;
  overlay.appendChild(div);
  return div;
}

function annotOverlayClass(type: number): string {
  switch (type) {
    case ANNOT_HIGHLIGHT:
      return "annot-highlight";
    case ANNOT_UNDERLINE:
      return "annot-underline";
    case ANNOT_SQUIGGLY:
      return "annot-squiggly";
    case ANNOT_STRIKEOUT:
      return "annot-strikeout";
    case ANNOT_TEXT:
      return "annot-note";
    default:
      return "annot-shape";
  }
}

function updateOverlays(tab: Tab, slot: PageSlot): void {
  slot.overlay.replaceChildren();
  const hits = tab.searchHits;
  for (let i = 0; i < hits.length; i++) {
    const hit = hits[i];
    if (hit.pageNo !== slot.pageNo) continue;
    drawOverlayRect(slot.overlay, tab, hit.rect, i === tab.searchIndex ? "overlay-hit current" : "overlay-hit");
  }
  for (const annot of tab.annotations) {
    if (annot.pageNo !== slot.pageNo) continue;
    const color = annotColorHex(annot.color);
    const rects = annot.rects.length > 0 ? annot.rects : [annot.bounds];
    for (const r of rects) {
      const div = drawOverlayRect(slot.overlay, tab, r, `overlay-annot ${annotOverlayClass(annot.annotType)}`);
      if (!div) continue;
      if (annot.annotType === ANNOT_HIGHLIGHT) div.style.backgroundColor = `${color}66`;
      else if (annot.annotType === ANNOT_UNDERLINE) div.style.borderBottomColor = color;
      else if (annot.annotType === ANNOT_SQUIGGLY) div.style.textDecorationColor = color;
      else if (annot.annotType === ANNOT_STRIKEOUT) div.style.backgroundColor = color;
      else div.style.borderColor = color;
      if (annot.content) div.title = annot.content;
    }
  }
  const ocrLines = tab.ocrLines.get(slot.pageNo);
  if (ocrLines) {
    for (const line of ocrLines) {
      const div = drawOverlayRect(slot.overlay, tab, line.rect, "overlay-ocr");
      if (div) div.title = line.text;
    }
  }
  const sel = tab.selection;
  if (sel && sel.pageNo === slot.pageNo) {
    const entry = geometryEntry(tab, slot.pageNo);
    if (entry) {
      const rects = selectionLineRects(entry.geometry.chars, sel.start, sel.end);
      for (const r of rects) drawOverlayRect(slot.overlay, tab, r, "overlay-selection");
    }
  }
  if (ttsState.active && ttsState.tabId === tab.id && ttsState.pageNo === slot.pageNo) {
    const entry = geometryEntry(tab, slot.pageNo);
    if (entry && ttsState.rangeStart >= 0) {
      const start = ttsState.rangeStart;
      const end = start + Math.max(ttsState.rangeLen, 6);
      const rects: CoreRect[] = [];
      for (const ch of entry.geometry.chars) {
        if (ch.byteOffset + ch.byteLength <= start) continue;
        if (ch.byteOffset >= end) break;
        rects.push(ch.rect);
      }
      for (const r of rects) drawOverlayRect(slot.overlay, tab, r, "overlay-tts");
    }
  }
}

function createSlot(tab: Tab, pageNo: number, layout: Layout): PageSlot {
  const el = document.createElement("div");
  el.className = "page-slot loading";
  el.dataset.page = String(pageNo);
  el.style.width = `${layout.cssW}px`;
  el.style.height = `${layout.cssH}px`;
  el.style.left = `${(layout.containerW - layout.cssW) / 2}px`;
  el.style.top = `${layout.pad + (pageNo - 1) * layout.stride}px`;
  const canvas = document.createElement("canvas");
  const overlay = document.createElement("div");
  overlay.className = "overlay-layer";
  el.append(canvas, overlay);
  const slot: PageSlot = { pageNo, el, canvas, overlay, token: 1, rendered: false };
  el.addEventListener("pointerdown", (ev) => void onPointerDown(ev, tab, pageNo));
  el.addEventListener("dblclick", (ev) => void onDoubleClick(ev, tab, pageNo));
  pagesEl.appendChild(el);
  return slot;
}

async function renderSlot(tab: Tab, slot: PageSlot, layout: Layout): Promise<void> {
  const token = slot.token;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const renderZoom = layout.zoom * dpr;
  try {
    const tile = await api.renderPageTile(tab.docId, slot.pageNo, renderZoom, tab.rotation);
    if (slot.token !== token || activeSlots.get(slot.pageNo) !== slot || tab.id !== state.activeTabId) return;
    if (tile.width <= 0 || tile.height <= 0) throw new Error("empty tile");
    slot.canvas.width = tile.width;
    slot.canvas.height = tile.height;
    const ctx = slot.canvas.getContext("2d");
    if (!ctx) throw new Error("no 2d context");
    ctx.putImageData(new ImageData(tile.rgba, tile.width, tile.height), 0, 0);
    slot.el.classList.remove("loading", "error");
    slot.rendered = true;
    updateOverlays(tab, slot);
    void ensureGeometry(tab, slot.pageNo).catch(() => undefined);
  } catch {
    if (slot.token !== token || activeSlots.get(slot.pageNo) !== slot) return;
    slot.el.classList.remove("loading");
    slot.el.classList.add("error");
  }
}

function renderVisible(): void {
  renderRaf = 0;
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) return;
  const layout = computeLayout(tab);
  tab.layout = layout;
  pagesEl.style.width = `${layout.containerW}px`;
  pagesEl.style.height = `${layout.pad * 2 + tab.pageCount * layout.stride - layout.gap}px`;
  const scrollTop = viewer.scrollTop;
  const viewH = viewer.clientHeight;
  const first = Math.max(1, Math.floor((scrollTop - layout.pad) / layout.stride) + 1);
  const last = Math.min(tab.pageCount, Math.ceil((scrollTop + viewH - layout.pad) / layout.stride) + 1);
  const minPage = Math.max(1, first - 1);
  const maxPage = Math.min(tab.pageCount, last + 1);
  for (const [pageNo, slot] of [...activeSlots.entries()]) {
    if (pageNo < first - 2 || pageNo > last + 2) {
      slot.token++;
      slot.el.remove();
      activeSlots.delete(pageNo);
    }
  }
  for (let pageNo = minPage; pageNo <= maxPage; pageNo++) {
    let slot = activeSlots.get(pageNo);
    if (!slot) {
      slot = createSlot(tab, pageNo, layout);
      activeSlots.set(pageNo, slot);
      updateOverlays(tab, slot);
      void renderSlot(tab, slot, layout);
    } else {
      slot.el.style.left = `${(layout.containerW - layout.cssW) / 2}px`;
      slot.el.style.top = `${layout.pad + (pageNo - 1) * layout.stride}px`;
      slot.el.style.width = `${layout.cssW}px`;
      slot.el.style.height = `${layout.cssH}px`;
    }
  }
  if (tab.selection) updateOverlaysForSelection(tab);
}

function scheduleRender(): void {
  if (renderRaf) return;
  renderRaf = window.requestAnimationFrame(() => renderVisible());
}

function refreshLayout(anchorPage: boolean): void {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) return;
  const page = anchorPage ? tab.currentPage : tab.currentPage;
  const layout = computeLayout(tab);
  tab.layout = layout;
  pagesEl.style.width = `${layout.containerW}px`;
  pagesEl.style.height = `${layout.pad * 2 + tab.pageCount * layout.stride - layout.gap}px`;
  if (anchorPage) {
    viewer.scrollTop = layout.pad + (page - 1) * layout.stride;
  }
  for (const slot of activeSlots.values()) {
    slot.token++;
  }
  activeSlots.clear();
  pagesEl.replaceChildren();
  renderVisible();
  updateStatus();
}

function computeCurrentPageFromScroll(tab: Tab): number {
  const layout = tab.layout;
  if (!layout) return tab.currentPage;
  const probe = viewer.scrollTop + viewer.clientHeight * 0.35;
  const page = Math.floor((probe - layout.pad) / layout.stride) + 1;
  return Math.max(1, Math.min(Math.max(1, tab.pageCount), page));
}

function onViewerScroll(): void {
  const tab = activeTab();
  if (!tab) return;
  hideContextMenu();
  tab.scrollTop = viewer.scrollTop;
  const page = computeCurrentPageFromScroll(tab);
  if (page !== tab.currentPage) {
    tab.currentPage = page;
    updateStatus();
    schedulePersist();
  }
  scheduleRender();
}

function updateTabTitle(tab: Tab): void {
  const title = tab.meta.title || basename(tab.path);
  tab.title = title;
  void api.setWindowTitle(`${title} - SumatraPDF Plus`);
}

function selectTab(tabId: number): void {
  const old = activeTab();
  if (old && old.id === tabId) return;
  if (ttsState.active && ttsState.tabId !== tabId) stopTts();
  if (ttsState.mediaActive && ttsState.mediaTabId !== tabId) stopMediaPlayback();
  if (old) old.scrollTop = viewer.scrollTop;
  state.activeTabId = tabId;
  const tab = activeTab();
  clearActivePages();
  hideContextMenu();
  renderTabs();
  if (!tab) {
    showWelcome();
    renderSidebar();
    return;
  }
  welcomeEl.hidden = true;
  docEmptyEl.hidden = tab.pageCount > 0;
  pagesEl.hidden = tab.pageCount <= 0;
  const layout = computeLayout(tab);
  tab.layout = layout;
  pagesEl.style.width = `${layout.containerW}px`;
  pagesEl.style.height = `${layout.pad * 2 + tab.pageCount * layout.stride - layout.gap}px`;
  const target = tab.currentPage;
  viewer.scrollTop = layout.pad + (target - 1) * layout.stride;
  renderVisible();
  renderSidebar();
  updateStatus();
  updateTabTitle(tab);
  if (tab.searchQuery) {
    findInput.value = tab.searchQuery;
    findCase.checked = tab.searchMatchCase;
    updateSearchResults(tab);
  } else {
    findInput.value = "";
    findCount.textContent = "";
  }
  schedulePersist();
}

function openSearchBar(): void {
  findbar.hidden = false;
  const tab = activeTab();
  if (tab) {
    findInput.value = tab.searchQuery;
    findCase.checked = tab.searchMatchCase;
  }
  findInput.focus();
  findInput.select();
}

function closeSearchBar(): void {
  findbar.hidden = true;
  const tab = activeTab();
  if (tab && state.sidebarView === "search") {
    updateSearchResults(tab);
  }
}

function updateSidebarView(view: SidebarView): void {
  state.sidebarView = view;
  const tab = activeTab();
  if (tab) tab.sidebarView = view;
  renderSidebar();
}

function toggleSidebar(): void {
  state.sidebarVisible = !state.sidebarVisible;
  renderSidebarTabs();
  if (state.sidebarVisible) renderSidebar();
  else disconnectThumbs();
  void api
    .settingsSetBool("ShowToc", state.sidebarVisible)
    .then(() => api.settingsSave())
    .catch(() => undefined);
}

function schedulePersist(): void {
  window.clearTimeout(persistTimer);
  persistTimer = window.setTimeout(() => void persistWorkspace(), 600);
}

async function persistWorkspace(): Promise<void> {
  const active = activeTab();
  if (active) {
    active.scrollTop = viewer.scrollTop;
    try {
      await api.saveDocState(
        active.docId,
        active.currentPage,
        persistZoomString(active),
        active.rotation,
        0,
        active.scrollTop,
      );
    } catch {
      // ignore transient persistence failures
    }
  }
  const tabs: SessionTab[] = state.tabs.map((t) => ({
    path: t.path,
    pageNo: t.currentPage,
    zoom: persistZoomString(t),
    rotation: t.rotation,
  }));
  const activeIndex = Math.max(
    0,
    state.tabs.findIndex((t) => t.id === state.activeTabId),
  );
  try {
    await api.saveSession(tabs, activeIndex);
  } catch {
    // ignore transient persistence failures
  }
}

async function reloadBookmarks(tab: Tab): Promise<void> {
  try {
    tab.bookmarks = await api.getBookmarks(tab.docId);
  } catch {
    tab.bookmarks = [];
  }
  if (activeTab()?.id === tab.id && state.sidebarView === "bookmarks") renderSidebar();
}

async function withPasswordPrompt(path: string, message: string): Promise<string | null> {
  return new Promise((resolve) => {
    const backdrop = document.createElement("div");
    backdrop.className = "modal-backdrop";
    const modal = document.createElement("form");
    modal.className = "modal";
    modal.setAttribute("role", "dialog");
    modal.setAttribute("aria-modal", "true");
    const title = document.createElement("h2");
    title.textContent = "需要打开密码";
    const desc = document.createElement("p");
    desc.textContent = `${message}：${basename(path)}`;
    const input = document.createElement("input");
    input.className = "input";
    input.type = "password";
    input.placeholder = "请输入密码";
    input.autocomplete = "off";
    const error = document.createElement("div");
    error.className = "modal-error";
    const actions = document.createElement("div");
    actions.className = "modal-actions";
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.className = "btn";
    cancel.textContent = "取消";
    const ok = document.createElement("button");
    ok.type = "submit";
    ok.className = "btn primary";
    ok.textContent = "确定";
    actions.append(cancel, ok);
    modal.append(title, desc, input, error, actions);
    backdrop.appendChild(modal);
    modalRoot.appendChild(backdrop);
    const close = (value: string | null) => {
      backdrop.remove();
      resolve(value);
    };
    cancel.addEventListener("click", () => close(null));
    modal.addEventListener("submit", (ev) => {
      ev.preventDefault();
      if (!input.value) {
        error.textContent = "请输入密码";
        input.focus();
        return;
      }
      close(input.value);
    });
    input.focus();
  });
}

function showErrorModal(path: string, message: string): void {
  const backdrop = document.createElement("div");
  backdrop.className = "modal-backdrop";
  const modal = document.createElement("div");
  modal.className = "modal";
  modal.setAttribute("role", "alertdialog");
  modal.setAttribute("aria-modal", "true");
  const title = document.createElement("h2");
  title.textContent = "无法打开文档";
  const p = document.createElement("p");
  p.textContent = path ? `${basename(path)}：${message}` : message;
  const actions = document.createElement("div");
  actions.className = "modal-actions";
  const ok = document.createElement("button");
  ok.type = "button";
  ok.className = "btn primary";
  ok.textContent = "关闭";
  ok.addEventListener("click", () => backdrop.remove());
  actions.appendChild(ok);
  modal.append(title, p, actions);
  backdrop.appendChild(modal);
  modalRoot.appendChild(backdrop);
  ok.focus();
}

async function openOne(path: string, promptMessage?: string): Promise<Tab | null> {
  let password: string | undefined;
  for (;;) {
    try {
      const meta = await api.openDocument(path, password);
      return await createTabFromMeta(meta);
    } catch (err) {
      if (isApiError(err) && err.code === 8) {
        const msg = err.message.includes("incorrect") ? "密码不正确，请重新输入" : err.message || promptMessage || "此文档受密码保护";
        const pwd = await withPasswordPrompt(path, msg);
        if (pwd == null) return null;
        password = pwd;
        continue;
      }
      throw err;
    }
  }
}

async function createTabFromMeta(meta: DocInfo): Promise<Tab> {
  let loading = await api.is_loading(meta.id);
  for (let i = 0; loading && i < 400; i++) {
    await sleep(40);
    loading = await api.is_loading(meta.id);
  }
  let pageCount = meta.pageCount;
  try {
    pageCount = await api.getPageCount(meta.id);
  } catch {
    pageCount = meta.pageCount;
  }
  let pageSize: PageSize = { width: 595, height: 842 };
  if (pageCount > 0) {
    try {
      pageSize = await api.getPageSize(meta.id, 1);
    } catch {
      pageSize = { width: 595, height: 842 };
    }
  }
  let toc: TocItem[] = [];
  let bookmarks: Bookmark[] = [];
  let annotations: Annotation[] = [];
  let mediaOverlays: MediaOverlayPar[] = [];
  try {
    [toc, bookmarks] = await Promise.all([api.getToc(meta.id), api.getBookmarks(meta.id)]);
  } catch {
    // missing toc/bookmarks should not fail opening
  }
  try {
    annotations = await api.getAnnotations(meta.id);
  } catch {
    annotations = [];
  }
  try {
    mediaOverlays = await api.getMediaOverlays(meta.id);
  } catch {
    mediaOverlays = [];
  }
  const tab: Tab = {
    id: nextTabId++,
    docId: meta.id,
    path: meta.filePath || meta.title,
    title: meta.title || basename(meta.filePath),
    meta,
    pageCount,
    pageSize,
    currentPage: 1,
    zoomMode: "fit-width",
    zoom: 1,
    rotation: 0,
    layout: {
      zoom: 1,
      cssW: pageSize.width,
      cssH: pageSize.height,
      gap: PAGE_GAP,
      pad: PAGE_PAD,
      stride: pageSize.height + PAGE_GAP,
      containerW: pageSize.width + PAGE_PAD * 2,
      rotated: false,
    },
    toc,
    bookmarks,
    annotations,
    annotationsDirty: false,
    mediaOverlays,
    ocrLines: new Map<number, OcrLine[]>(),
    searchQuery: "",
    searchMatchCase: false,
    searchHits: [],
    searchIndex: -1,
    searchSeq: 0,
    searchPending: false,
    geometry: new Map(),
    geometryPromises: new Map(),
    pageLabels: new Map(),
    selection: null,
    history: [1],
    historyIndex: 0,
    sidebarView: state.sidebarView,
    scrollTop: 0,
    loading: false,
  };
  try {
    const saved = await api.getSavedState(meta.id);
    if (saved.pageNo >= 1 && saved.pageNo <= pageCount) {
      tab.currentPage = saved.pageNo;
      tab.history = [tab.currentPage];
      tab.historyIndex = 0;
    }
    parseSavedZoom(tab, saved.zoom);
    tab.rotation = ((saved.rotation % 360) + 360) % 360;
    tab.scrollTop = saved.scrollY || 0;
  } catch {
    // first open has no saved state
  }
  state.tabs.push(tab);
  return tab;
}

async function openPaths(paths: string[]): Promise<void> {
  const clean = paths.filter((p) => typeof p === "string" && p.trim().length > 0);
  if (clean.length === 0) return;
  state.busyCount++;
  updateStatus();
  let openedId: number | null = null;
  let openedCount = 0;
  try {
    for (const path of clean) {
      try {
        const tab = await openOne(path);
        if (tab) {
          openedId = tab.id;
          openedCount++;
        }
      } catch (err) {
        showErrorModal(path, errorMessage(err));
      }
    }
  } finally {
    state.busyCount = Math.max(0, state.busyCount - 1);
  }
  if (openedId != null) {
    selectTab(openedId);
    schedulePersist();
  } else {
    updateStatus();
  }
  if (openedCount > 1) showToast(`已打开 ${openedCount} 个文档`);
}

async function closeTab(tabId: number): Promise<void> {
  const idx = state.tabs.findIndex((t) => t.id === tabId);
  if (idx < 0) return;
  if (ttsState.tabId === tabId) stopTts();
  if (ttsState.mediaTabId === tabId) stopMediaPlayback();
  const tab = state.tabs[idx];
  if (tab.id === state.activeTabId) {
    schedulePersist();
    try {
      await api.saveDocState(
        tab.docId,
        tab.currentPage,
        persistZoomString(tab),
        tab.rotation,
        0,
        viewer.scrollTop,
      );
    } catch {
      // ignore
    }
  }
  state.tabs.splice(idx, 1);
  try {
    await api.closeDocument(tab.docId);
  } catch {
    // document may already be closed
  }
  if (state.activeTabId === tabId) {
    state.activeTabId = null;
    clearActivePages();
    const next = state.tabs[Math.min(idx, state.tabs.length - 1)];
    if (next) {
      state.activeTabId = next.id;
      selectTab(next.id);
    } else {
      renderTabs();
      renderSidebar();
      showWelcome();
      void api.setWindowTitle("SumatraPDF Plus");
    }
  } else {
    renderTabs();
  }
  schedulePersist();
}

async function restoreSession(): Promise<void> {
  let sessionTabs: SessionTab[] = [];
  let activeIndex = 0;
  try {
    const session = await api.sessionGet();
    sessionTabs = session.tabs.filter((t) => t.path);
    activeIndex = session.activeIndex;
  } catch {
    showWelcome();
    return;
  }
  if (sessionTabs.length === 0) {
    showWelcome();
    return;
  }
  state.busyCount++;
  updateStatus();
  const openedByIndex = new Map<number, Tab>();
  try {
    for (let i = 0; i < sessionTabs.length; i++) {
      const st = sessionTabs[i];
      try {
        const tab = await openOne(st.path);
        if (tab) {
          openedByIndex.set(i, tab);
          if (st.pageNo >= 1 && st.pageNo <= tab.pageCount) {
            tab.currentPage = st.pageNo;
            tab.history = [st.pageNo];
            tab.historyIndex = 0;
          }
          if (st.rotation) tab.rotation = ((st.rotation % 360) + 360) % 360;
          parseSavedZoom(tab, st.zoom);
        }
      } catch {
        // skip missing or broken session entries
      }
    }
  } finally {
    state.busyCount = Math.max(0, state.busyCount - 1);
  }
  if (openedByIndex.size === 0) {
    showWelcome();
    updateStatus();
    return;
  }
  const target = openedByIndex.get(activeIndex) || [...openedByIndex.values()][openedByIndex.size - 1];
  selectTab(target.id);
  if (activeTab()?.pageCount === 0) {
    docEmptyEl.hidden = false;
    pagesEl.hidden = true;
  }
  schedulePersist();
}

async function addBookmarkForCurrentPage(): Promise<void> {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) return;
  const pageNo = tab.currentPage;
  let pageLabel = tab.pageLabels.get(pageNo) || "";
  if (!pageLabel) {
    try {
      pageLabel = await api.getPageLabel(tab.docId, pageNo);
      tab.pageLabels.set(pageNo, pageLabel);
    } catch {
      pageLabel = "";
    }
  }
  const name = pageLabel && pageLabel !== String(pageNo) ? `第 ${pageLabel} 页` : `第 ${pageNo} 页`;
  try {
    await api.addBookmark(tab.docId, pageNo, name);
    await reloadBookmarks(tab);
    showToast("已添加书签");
  } catch (err) {
    showToast(`添加书签失败：${errorMessage(err)}`);
  }
}

async function deleteBookmarkForCurrentPage(): Promise<void> {
  const tab = activeTab();
  if (!tab) return;
  const pageNo = tab.currentPage;
  if (!tab.bookmarks.some((b) => b.pageNo === pageNo)) {
    showToast("当前页没有书签");
    return;
  }
  try {
    await api.deleteBookmark(tab.docId, pageNo);
    await reloadBookmarks(tab);
    showToast("已删除书签");
  } catch (err) {
    showToast(`删除书签失败：${errorMessage(err)}`);
  }
}

function zoomBy(factor: number): void {
  const tab = activeTab();
  if (!tab) return;
  const current = computeLayout(tab).zoom;
  tab.zoomMode = "custom";
  tab.zoom = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, current * factor));
  refreshLayout(true);
}

function setCustomZoom(zoom: number): void {
  const tab = activeTab();
  if (!tab) return;
  tab.zoomMode = "custom";
  tab.zoom = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, zoom));
  refreshLayout(true);
}

function setFitWidth(): void {
  const tab = activeTab();
  if (!tab) return;
  tab.zoomMode = "fit-width";
  refreshLayout(true);
}

function rotateTab(delta: number): void {
  const tab = activeTab();
  if (!tab) return;
  tab.rotation = ((tab.rotation + delta) % 360 + 360) % 360;
  tab.selection = null;
  refreshLayout(true);
}

async function toggleTheme(): Promise<void> {
  try {
    let targetName: string;
    if (state.theme.isDark) {
      try {
        targetName = await api.settingsGetString("LastLightTheme");
      } catch {
        targetName = "Light-Warm";
      }
      if (!targetName) targetName = "Light-Warm";
    } else {
      try {
        targetName = await api.settingsGetString("LastDarkTheme");
      } catch {
        targetName = "Dark-Dracula";
      }
      if (!targetName) targetName = "Dark-Dracula";
    }
    const theme = await api.themeSet(targetName);
    applyTheme(theme);
    if (activeTab()) refreshLayout(true);
    schedulePersist();
    showToast(`主题：${theme.name}`);
  } catch (err) {
    showToast(`切换主题失败：${errorMessage(err)}`);
  }
}

async function setDocumentColorMode(mode: "theme" | "original"): Promise<void> {
  try {
    await api.settingsSetString("DocumentColorMode", mode);
    await api.settingsSave();
    if (activeTab()) refreshLayout(true);
    showToast(mode === "theme" ? "文档配色：跟随主题" : "文档配色：原始颜色");
  } catch (err) {
    showToast(`设置文档配色失败：${errorMessage(err)}`);
  }
}

async function onPointerDown(ev: PointerEvent, tab: Tab, pageNo: number): Promise<void> {
  if (ev.button !== 0) return;
  const target = ev.currentTarget as HTMLDivElement;
  hideContextMenu();
  const layout = tab.layout;
  if (!layout) return;
  ev.preventDefault();
  const rect = target.getBoundingClientRect();
  const px = ev.clientX - rect.left;
  const py = ev.clientY - rect.top;
  const pagePoint = inversePoint(tab.rotation, tab.pageSize.width, tab.pageSize.height, px, py, layout.zoom);
  let entry: PageGeometryCacheEntry;
  try {
    entry = await ensureGeometry(tab, pageNo);
  } catch {
    return;
  }
  if (tab.id !== state.activeTabId) return;
  const idx = hitTestChar(entry.geometry, pagePoint.x, pagePoint.y);
  if (idx < 0) {
    tab.selection = null;
    const slot = activeSlots.get(pageNo);
    if (slot) updateOverlays(tab, slot);
    return;
  }
  const sel = selectionForRange(tab, entry, idx, idx);
  sel.pageNo = pageNo;
  tab.selection = sel;
  dragging = { tabId: tab.id, pageNo, anchor: idx };
  const slot = activeSlots.get(pageNo);
  if (slot) updateOverlays(tab, slot);
  window.addEventListener("pointermove", onPointerMove);
  window.addEventListener("pointerup", onPointerUp, { once: true });
}

function slotPoint(tab: Tab, pageNo: number, ev: PointerEvent): { slot: PageSlot; x: number; y: number } | null {
  const slot = activeSlots.get(pageNo);
  if (!slot) return null;
  const rect = slot.el.getBoundingClientRect();
  const cssX = ev.clientX - rect.left;
  const cssY = ev.clientY - rect.top;
  const pt = inversePoint(tab.rotation, tab.pageSize.width, tab.pageSize.height, cssX, cssY, tab.layout.zoom);
  return { slot, x: pt.x, y: pt.y };
}

function onPointerMove(ev: PointerEvent): void {
  if (!dragging) return;
  const tab = activeTab();
  if (!tab || tab.id !== dragging.tabId) return;
  const pos = slotPoint(tab, dragging.pageNo, ev);
  if (!pos) return;
  const entry = geometryEntry(tab, dragging.pageNo);
  if (!entry) return;
  const idx = hitTestChar(entry.geometry, pos.x, pos.y);
  if (idx < 0) return;
  const sel = selectionForRange(tab, entry, dragging.anchor, idx);
  sel.pageNo = dragging.pageNo;
  tab.selection = sel;
  updateOverlays(tab, pos.slot);
}

function onPointerUp(): void {
  dragging = null;
  window.removeEventListener("pointermove", onPointerMove);
  const tab = activeTab();
  if (tab?.selection && tab.selection.start === tab.selection.end && tab.selection.text.length === 0) {
    // keep single-character selection (useful for copy); no-op
  }
  updateStatus();
}

async function onDoubleClick(ev: MouseEvent, tab: Tab, pageNo: number): Promise<void> {
  const slot = activeSlots.get(pageNo);
  if (!slot) return;
  const rect = slot.el.getBoundingClientRect();
  const pagePoint = inversePoint(tab.rotation, tab.pageSize.width, tab.pageSize.height, ev.clientX - rect.left, ev.clientY - rect.top, tab.layout.zoom);
  let entry: PageGeometryCacheEntry;
  try {
    entry = await ensureGeometry(tab, pageNo);
  } catch {
    return;
  }
  const idx = hitTestChar(entry.geometry, pagePoint.x, pagePoint.y);
  if (idx < 0) return;
  const chars = entry.geometry.chars;
  const decoder = new TextDecoder();
  const textAt = (i: number) => {
    const b = chars[i];
    return decoder.decode(entry.bytes.subarray(b.byteOffset, b.byteOffset + b.byteLength));
  };
  const isWordChar = (s: string) => /\S/.test(s) && !/[.,;:!?()\[\]{}"']/.test(s);
  let lo = idx;
  let hi = idx;
  if (isWordChar(textAt(idx))) {
    while (lo > 0 && isWordChar(textAt(lo - 1))) lo--;
    while (hi + 1 < chars.length && isWordChar(textAt(hi + 1))) hi++;
  }
  const sel = selectionForRange(tab, entry, lo, hi);
  sel.pageNo = pageNo;
  tab.selection = sel;
  updateOverlays(tab, slot);
}

function hideContextMenu(): void {
  contextMenu.hidden = true;
}

function showContextMenu(ev: MouseEvent): void {
  const tab = activeTab();
  if (!tab) return;
  ev.preventDefault();
  hideContextMenu();
  const copyBtn = contextMenu.querySelector<HTMLButtonElement>('[data-action="copy"]');
  if (copyBtn) copyBtn.disabled = !tab.selection?.text;
  const hasSelection = !!(tab.selection && tab.selection.pageNo >= 1 && tab.selection.text);
  for (const action of ["annot-highlight", "annot-underline", "annot-strikeout", "annot-squiggly"]) {
    const btn = contextMenu.querySelector<HTMLButtonElement>(`[data-action="${action}"]`);
    if (btn) btn.disabled = !hasSelection;
  }
  const saveBtn = contextMenu.querySelector<HTMLButtonElement>('[data-action="annot-save"]');
  if (saveBtn) saveBtn.disabled = !tab.annotationsDirty;
  contextMenu.hidden = false;
  const menuRect = contextMenu.getBoundingClientRect();
  const x = Math.min(ev.clientX, window.innerWidth - menuRect.width - 8);
  const y = Math.min(ev.clientY, window.innerHeight - menuRect.height - 8);
  contextMenu.style.left = `${Math.max(8, x)}px`;
  contextMenu.style.top = `${Math.max(8, y)}px`;
}

function handleContextAction(action: string): void {
  const tab = activeTab();
  hideContextMenu();
  if (!tab && action !== "toggle-theme") return;
  switch (action) {
    case "copy":
      void copySelection();
      break;
    case "select-all":
      selectAllCurrentPage();
      break;
    case "bookmark-add":
      void addBookmarkForCurrentPage();
      break;
    case "bookmark-del":
      void deleteBookmarkForCurrentPage();
      break;
    case "annot-highlight":
      void createMarkupAnnotation(ANNOT_HIGHLIGHT);
      break;
    case "annot-underline":
      void createMarkupAnnotation(ANNOT_UNDERLINE);
      break;
    case "annot-strikeout":
      void createMarkupAnnotation(ANNOT_STRIKEOUT);
      break;
    case "annot-squiggly":
      void createMarkupAnnotation(ANNOT_SQUIGGLY);
      break;
    case "annot-note":
      void addNoteAnnotation();
      break;
    case "annot-save":
      void saveAnnotationsForTab(tab);
      break;
    case "fit-width":
      setFitWidth();
      break;
    case "actual-size":
      setCustomZoom(1);
      break;
    case "toggle-theme":
      void toggleTheme();
      break;
    case "color-theme":
      void setDocumentColorMode("theme");
      break;
    case "color-original":
      void setDocumentColorMode("original");
      break;
  }
}

function handleMenuCommand(command: string): void {
  const tab = activeTab();
  switch (command) {
    case "CmdOpenFile":
      void openPicker();
      break;
    case "CmdCloseCurrentDocument":
      if (tab) void closeTab(tab.id);
      break;
    case "CmdCopySelection":
      if (
        document.activeElement instanceof HTMLInputElement ||
        document.activeElement instanceof HTMLTextAreaElement
      ) {
        document.execCommand("copy");
      } else {
        void copySelection();
      }
      break;
    case "CmdSelectAll":
      if (document.activeElement instanceof HTMLInputElement) {
        document.activeElement.select();
      } else {
        selectAllCurrentPage();
      }
      break;
    case "CmdFindFirst":
      openSearchBar();
      break;
    case "CmdFindNext":
      if (tab) gotoSearchHit(tab, 1);
      break;
    case "CmdFindPrev":
      if (tab) gotoSearchHit(tab, -1);
      break;
    case "CmdToggleTableOfContents":
      toggleSidebar();
      break;
    case "CmdFavoriteAdd":
      void addBookmarkForCurrentPage();
      break;
    case "CmdFavoriteDel":
      void deleteBookmarkForCurrentPage();
      break;
    case "CmdToggleLightDarkTheme":
      void toggleTheme();
      break;
    case "CmdZoomIn":
      zoomBy(1.15);
      break;
    case "CmdZoomOut":
      zoomBy(1 / 1.15);
      break;
    case "CmdZoomActualSize":
      setCustomZoom(1);
      break;
    case "CmdZoomFitWidth":
      setFitWidth();
      break;
    case "CmdRotateLeft":
      rotateTab(-90);
      break;
    case "CmdRotateRight":
      rotateTab(90);
      break;
    case "CmdSaveAnnotations":
      if (tab) void saveAnnotationsForTab(tab);
      break;
    case "CmdToggleReadAloud":
      if (ttsbar.hidden) void openTtsBar();
      if (ttsState.active) stopTts();
      else void startReadCurrentPage();
      break;
    case "CmdTranslateSelection":
      void translateSelectionAction();
      break;
    case "CmdWordLookup":
      void lookupWordAction();
      break;
    case "CmdAiGenerateToc":
      void generateAiTocAction();
      break;
    case "CmdAiSettings":
      openAiSettingsModal();
      break;
    case "CmdCheckForUpdates":
      void checkUpdatesAction();
      break;
    case "CmdExportPageImage":
      openExportImageModal();
      break;
    case "CmdOcrPage":
      void ocrRecognizePageAction();
      break;
    case "CmdOcrStatus":
      void ocrStatusModal();
      break;
    case "CmdViewCrashLogs":
      void viewCrashLogsAction();
      break;
    case "CmdAbout":
      showToast("SumatraPDF Plus · macOS 预览版");
      break;
    case "CmdExit":
      void (async () => {
        await persistWorkspace();
        await api.persistWindowBounds().catch(() => undefined);
        await api.quitApp().catch(() => undefined);
      })();
      break;
  }
}

async function openPicker(): Promise<void> {
  try {
    const files = await api.pickFiles(true);
    if (files.length > 0) await openPaths(files);
  } catch (err) {
    showToast(`打开文件失败：${errorMessage(err)}`);
  }
}

interface TtsRuntime {
  active: boolean;
  tabId: number | null;
  pageNo: number;
  state: number;
  rangeStart: number;
  rangeLen: number;
  edge: boolean;
  mediaActive: boolean;
  mediaTabId: number | null;
  mediaParIndex: number;
  mediaState: number;
}

const ttsState: TtsRuntime = {
  active: false,
  tabId: null,
  pageNo: 0,
  state: 0,
  rangeStart: -1,
  rangeLen: 0,
  edge: false,
  mediaActive: false,
  mediaTabId: null,
  mediaParIndex: 0,
  mediaState: 0,
};

const EDGE_TTS_VOICES: TtsVoice[] = [
  { id: "zh-CN-liaoning-XiaobeiNeural", name: "女声 | 晓北（辽宁）", language: "zh-CN" },
  { id: "zh-CN-XiaoxiaoNeural", name: "女声 | 晓晓", language: "zh-CN" },
  { id: "zh-CN-XiaoyiNeural", name: "女声 | 晓伊", language: "zh-CN" },
  { id: "zh-HK-HiuGaaiNeural", name: "女声 | 晓佳（香港）", language: "zh-HK" },
  { id: "zh-CN-YunjianNeural", name: "男声 | 云健", language: "zh-CN" },
  { id: "zh-CN-YunxiNeural", name: "男声 | 云希", language: "zh-CN" },
  { id: "zh-CN-YunyangNeural", name: "男声 | 云扬", language: "zh-CN" },
  { id: "zh-HK-WanLungNeural", name: "男声 | 云龙（香港）", language: "zh-HK" },
  { id: "en-US-AndrewNeural", name: "男声 | Andrew（美式英语）", language: "en-US" },
  { id: "en-GB-RyanNeural", name: "男声 | Ray（英式英语）", language: "en-GB" },
  { id: "en-GB-SoniaNeural", name: "女声 | Sonia（英式英语）", language: "en-GB" },
  { id: "en-US-AnaNeural", name: "女声 | Ana（美式英语）", language: "en-US" },
  { id: "en-US-EmmaNeural", name: "女声 | Emma（美式英语）", language: "en-US" },
];

let ttsVoices: TtsVoice[] = [];
let ttsVoicesLoaded = false;
let ttsTimer = 0;

function selectedTtsRate(): number {
  const value = Number.parseFloat(ttsRateSelect.value);
  return Number.isFinite(value) && value > 0 ? value : 1;
}

function updateTtsUi(): void {
  const labels: Record<number, string> = {
    0: "朗读已停止",
    1: ttsState.edge ? "正在朗读（在线语音）" : "正在朗读（系统语音）",
    2: "朗读已暂停",
    3: "朗读完成",
    4: "朗读失败",
  };
  ttsStatus.textContent = ttsState.active ? labels[ttsState.state] || "朗读" : "朗读";
  ttsPauseBtn.textContent = ttsState.state === 2 ? "继续" : "暂停";
  ttsPauseBtn.disabled = !ttsState.active;
  ttsStopBtn.disabled = !ttsState.active;
  const tab = activeTab();
  const hasMedia = !!tab && tab.mediaOverlays.length > 0;
  mediaInfo.hidden = !hasMedia;
  mediaPlayBtn.hidden = !hasMedia;
  mediaPauseBtn.hidden = !hasMedia;
  mediaStopBtn.hidden = !hasMedia;
  mediaPlayBtn.disabled = !hasMedia || ttsState.mediaActive;
  mediaPauseBtn.disabled = !ttsState.mediaActive;
  mediaStopBtn.disabled = !ttsState.mediaActive;
  mediaPauseBtn.textContent = ttsState.mediaState === 2 ? "继续媒体" : "暂停媒体";
  if (hasMedia && tab) {
    const total = tab.mediaOverlays.length;
    const idx = Math.min(total, ttsState.mediaParIndex + 1);
    if (ttsState.mediaActive) {
      mediaInfo.textContent =
        ttsState.mediaState === 2 ? `媒体叠加已暂停 · 第 ${idx} / ${total} 段` : `正在播放媒体叠加 · 第 ${idx} / ${total} 段`;
    } else {
      mediaInfo.textContent = `可用媒体叠加：共 ${total} 段`;
    }
  }
}

function renderTtsVoices(): void {
  const previous = ttsVoiceSelect.value;
  const edge = ttsEdgeCheck.checked;
  const voices = edge ? EDGE_TTS_VOICES : ttsVoices;
  ttsVoiceSelect.replaceChildren();
  for (const v of voices) {
    const option = document.createElement("option");
    option.value = v.id;
    option.textContent = edge ? v.name : `${v.name}（${v.language}）`;
    ttsVoiceSelect.appendChild(option);
  }
  if (voices.some((v) => v.id === previous)) {
    ttsVoiceSelect.value = previous;
  } else if (edge) {
    ttsVoiceSelect.value = "zh-CN-XiaoxiaoNeural";
  }
}

async function ensureTtsVoices(): Promise<void> {
  if (ttsVoicesLoaded) {
    renderTtsVoices();
    return;
  }
  ttsVoicesLoaded = true;
  renderTtsVoices();
  try {
    ttsVoices = await api.ttsVoices();
  } catch {
    ttsVoices = [];
  }
  const zh = ttsVoices.filter((v) => v.language.toLowerCase().startsWith("zh"));
  ttsVoices = [...zh, ...ttsVoices.filter((v) => !v.language.toLowerCase().startsWith("zh"))];
  if (!ttsEdgeCheck.checked) renderTtsVoices();
}

async function ensureMediaOverlays(tab: Tab): Promise<void> {
  if (tab.mediaOverlays.length > 0) return;
  try {
    tab.mediaOverlays = await api.getMediaOverlays(tab.docId);
  } catch {
    tab.mediaOverlays = [];
  }
}

async function openTtsBar(): Promise<void> {
  ttsbar.hidden = false;
  await ensureTtsVoices();
  const tab = activeTab();
  if (tab) await ensureMediaOverlays(tab);
  updateTtsUi();
}

function stopMediaPlayback(): void {
  if (!ttsState.mediaActive) return;
  ttsState.mediaActive = false;
  ttsState.mediaState = 0;
  void api.mediaOverlayStop().catch(() => undefined);
  updateTtsUi();
}

function stopTts(): void {
  window.clearTimeout(ttsTimer);
  const wasActive = ttsState.active;
  const tabId = ttsState.tabId;
  ttsState.active = false;
  ttsState.state = 0;
  ttsState.rangeStart = -1;
  ttsState.rangeLen = 0;
  void api.ttsStop().catch(() => undefined);
  if (wasActive) {
    const tab = state.tabs.find((t) => t.id === tabId);
    if (tab) refreshOverlaysForTab(tab);
  }
  updateTtsUi();
}

function closeTtsBar(): void {
  stopTts();
  stopMediaPlayback();
  ttsbar.hidden = true;
}

async function startReadCurrentPage(): Promise<void> {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) {
    showToast("请先打开文档");
    return;
  }
  const entry = geometryEntry(tab, tab.currentPage) || (await ensureGeometry(tab, tab.currentPage));
  const text = entry.geometry.text.trim();
  if (!text) {
    if (ttsState.active) {
      showToast("本页没有可朗读的文本");
      stopTts();
    } else {
      showToast("本页没有可朗读的文本");
    }
    return;
  }
  ttsState.active = true;
  ttsState.tabId = tab.id;
  ttsState.pageNo = tab.currentPage;
  ttsState.state = 1;
  ttsState.edge = false;
  ttsState.rangeStart = -1;
  ttsState.rangeLen = 0;
  try {
    await api.ttsStart(text, ttsVoiceSelect.value, selectedTtsRate(), ttsEdgeCheck.checked);
    updateTtsUi();
  } catch (err) {
    ttsState.active = false;
    showToast(`启动朗读失败：${errorMessage(err)}`);
    updateTtsUi();
  }
}

function togglePauseTts(): void {
  if (!ttsState.active) {
    void startReadCurrentPage();
    return;
  }
  if (ttsState.state === 2) {
    void api.ttsResume().catch((err) => showToast(`继续朗读失败：${errorMessage(err)}`));
  } else if (ttsState.state === 1) {
    void api.ttsPause().catch((err) => showToast(`暂停朗读失败：${errorMessage(err)}`));
  }
}

function continueReadNextPage(): void {
  const tab = activeTab();
  if (!tab || ttsState.tabId !== tab.id) {
    stopTts();
    return;
  }
  const next = ttsState.pageNo + 1;
  if (next > tab.pageCount) {
    stopTts();
    showToast("已朗读到文档末尾");
    return;
  }
  window.clearTimeout(ttsTimer);
  ttsTimer = window.setTimeout(() => {
    const current = activeTab();
    if (!current || current.id !== ttsState.tabId || !ttsState.active) return;
    navigateToPage(current, next, true);
    void startReadCurrentPage();
  }, 180);
}

async function startMediaOverlays(parIndex = 0): Promise<void> {
  const tab = activeTab();
  if (!tab) return;
  await ensureMediaOverlays(tab);
  if (tab.mediaOverlays.length === 0) {
    showToast("当前文档没有媒体叠加");
    updateTtsUi();
    return;
  }
  const index = Math.max(0, Math.min(tab.mediaOverlays.length - 1, parIndex));
  ttsState.mediaActive = true;
  ttsState.mediaTabId = tab.id;
  ttsState.mediaParIndex = index;
  ttsState.mediaState = 1;
  updateTtsUi();
  try {
    await api.mediaOverlayPlay(tab.docId, index, selectedTtsRate());
  } catch (err) {
    ttsState.mediaActive = false;
    ttsState.mediaState = 0;
    showToast(`播放媒体叠加失败：${errorMessage(err)}`);
    updateTtsUi();
  }
}

function togglePauseMedia(): void {
  if (!ttsState.mediaActive) {
    void startMediaOverlays(ttsState.mediaParIndex);
    return;
  }
  if (ttsState.mediaState === 2) {
    void api.mediaOverlayResume().catch((err) => showToast(`继续媒体失败：${errorMessage(err)}`));
  } else {
    void api.mediaOverlayPause().catch((err) => showToast(`暂停媒体失败：${errorMessage(err)}`));
  }
}

function handleTtsEvent(payload: { event: number; arg0: number; arg1: number }): void {
  if (payload.event === 10) {
    ttsState.state = payload.arg0;
    if (payload.arg1 === 1) ttsState.edge = true;
    updateTtsUi();
    if (payload.arg0 === 4) {
      showToast("朗读失败");
      stopTts();
    } else if (payload.arg0 === 3 && ttsState.active) {
      continueReadNextPage();
    }
  } else if (payload.event === 11 && ttsState.active) {
    ttsState.rangeStart = payload.arg0;
    ttsState.rangeLen = payload.arg1;
    const tab = state.tabs.find((t) => t.id === ttsState.tabId);
    if (tab) refreshOverlaysForTab(tab);
  } else if (payload.event === 20) {
    const stateValue = payload.arg0;
    const parIndex = payload.arg1;
    ttsState.mediaState = stateValue;
    if (stateValue === 4) {
      ttsState.mediaActive = false;
      showToast("媒体叠加播放失败");
    } else if (stateValue === 3 && ttsState.mediaActive) {
      const tab = activeTab();
      const next = parIndex + 1;
      if (tab && tab.id === ttsState.mediaTabId && next < tab.mediaOverlays.length) {
        void startMediaOverlays(next);
      } else {
        ttsState.mediaActive = false;
        ttsState.mediaState = 0;
        showToast("媒体叠加播放完成");
      }
    }
    updateTtsUi();
  } else if (payload.event === 21 && ttsState.mediaActive) {
    ttsState.mediaParIndex = payload.arg0;
    updateTtsUi();
  }
}

interface InfoModal {
  setText: (text: string) => void;
  close: () => void;
}

function openInfoModal(titleText: string, text: string, actions: HTMLElement[] = []): InfoModal {
  const backdrop = document.createElement("div");
  backdrop.className = "modal-backdrop";
  const modal = document.createElement("div");
  modal.className = "modal";
  modal.setAttribute("role", "dialog");
  modal.setAttribute("aria-modal", "true");
  const title = document.createElement("h2");
  title.textContent = titleText;
  const pre = document.createElement("pre");
  pre.className = "result-text";
  pre.textContent = text;
  const footer = document.createElement("div");
  footer.className = "modal-actions";
  const copy = document.createElement("button");
  copy.type = "button";
  copy.className = "btn";
  copy.textContent = "复制";
  copy.addEventListener("click", () => {
    void navigator.clipboard.writeText(pre.textContent || "").then(
      () => showToast("已复制到剪贴板"),
      () => showToast("复制失败"),
    );
  });
  const closeBtn = document.createElement("button");
  closeBtn.type = "button";
  closeBtn.className = "btn primary";
  closeBtn.textContent = "关闭";
  const close = () => backdrop.remove();
  closeBtn.addEventListener("click", close);
  footer.append(copy, ...actions, closeBtn);
  modal.append(title, pre, footer);
  backdrop.appendChild(modal);
  modalRoot.appendChild(backdrop);
  return {
    setText: (value: string) => {
      pre.textContent = value;
    },
    close,
  };
}

function aiConfig(): { baseUrl: string; apiKey: string; model: string; targetLang: string; lookupEndpoint: string } {
  return {
    baseUrl: localStorage.getItem("sumatra.ai.baseUrl") || "",
    apiKey: localStorage.getItem("sumatra.ai.apiKey") || "",
    model: localStorage.getItem("sumatra.ai.model") || "",
    targetLang: localStorage.getItem("sumatra.ai.targetLang") || "简体中文",
    lookupEndpoint: localStorage.getItem("sumatra.lookup.endpoint") || "",
  };
}

function openAiSettingsModal(): void {
  const cfg = aiConfig();
  const backdrop = document.createElement("div");
  backdrop.className = "modal-backdrop";
  const form = document.createElement("form");
  form.className = "modal wide";
  const title = document.createElement("h2");
  title.textContent = "AI 与翻译设置";
  const fields: Array<{ key: string; label: string; value: string; placeholder: string; password?: boolean }> = [
    { key: "sumatra.ai.baseUrl", label: "AI 接口地址", value: cfg.baseUrl, placeholder: "https://api.openai.com/v1" },
    { key: "sumatra.ai.apiKey", label: "API Key", value: cfg.apiKey, placeholder: "sk-…", password: true },
    { key: "sumatra.ai.model", label: "模型", value: cfg.model, placeholder: "gpt-4o-mini" },
    { key: "sumatra.ai.targetLang", label: "翻译目标语言", value: cfg.targetLang, placeholder: "简体中文" },
    { key: "sumatra.lookup.endpoint", label: "在线词典接口（可选）", value: cfg.lookupEndpoint, placeholder: "https://dict.youdao.com/suggest" },
  ];
  const inputs: Array<{ key: string; input: HTMLInputElement }> = [];
  form.appendChild(title);
  for (const f of fields) {
    const label = document.createElement("label");
    label.className = "form-field";
    const span = document.createElement("span");
    span.textContent = f.label;
    const input = document.createElement("input");
    input.className = "input";
    input.type = f.password ? "password" : "text";
    input.placeholder = f.placeholder;
    input.value = f.value;
    input.autocomplete = "off";
    label.append(span, input);
    form.appendChild(label);
    inputs.push({ key: f.key, input });
  }
  const status = document.createElement("p");
  status.className = "form-status";
  const actions = document.createElement("div");
  actions.className = "modal-actions";
  const testBtn = document.createElement("button");
  testBtn.type = "button";
  testBtn.className = "btn";
  testBtn.textContent = "测试连接";
  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.className = "btn";
  cancelBtn.textContent = "取消";
  const saveBtn = document.createElement("button");
  saveBtn.type = "submit";
  saveBtn.className = "btn primary";
  saveBtn.textContent = "保存";
  actions.append(testBtn, cancelBtn, saveBtn);
  form.append(status, actions);
  backdrop.appendChild(form);
  modalRoot.appendChild(backdrop);
  const readValues = () => {
    const map: Record<string, string> = {};
    for (const item of inputs) map[item.key] = item.input.value.trim();
    return map;
  };
  const save = () => {
    const values = readValues();
    for (const [key, value] of Object.entries(values)) {
      if (value) localStorage.setItem(key, value);
      else localStorage.removeItem(key);
    }
  };
  cancelBtn.addEventListener("click", () => backdrop.remove());
  testBtn.addEventListener("click", async () => {
    save();
    const values = readValues();
    if (!values["sumatra.ai.baseUrl"]) {
      status.textContent = "请先填写 AI 接口地址";
      return;
    }
    status.textContent = "正在测试连接…";
    try {
      const reply = await api.aiTestConnection(
        values["sumatra.ai.baseUrl"],
        values["sumatra.ai.apiKey"] || "",
        values["sumatra.ai.model"] || "",
      );
      status.textContent = `连接成功：${reply.slice(0, 60)}`;
    } catch (err) {
      status.textContent = `连接失败：${errorMessage(err)}`;
    }
  });
  form.addEventListener("submit", (ev) => {
    ev.preventDefault();
    save();
    backdrop.remove();
    showToast("已保存 AI 设置");
  });
  const first = inputs[0].input;
  first.focus();
  first.select();
}

function selectedTextForTools(): string {
  const tab = activeTab();
  if (!tab?.selection?.text) return "";
  return tab.selection.text.trim();
}

async function translateSelectionAction(): Promise<void> {
  const text = selectedTextForTools();
  if (!text) {
    showToast("请先选择要翻译的文本");
    return;
  }
  const cfg = aiConfig();
  if (!cfg.baseUrl) {
    showToast("请先在“工具 → AI 与翻译设置”配置接口");
    openAiSettingsModal();
    return;
  }
  const modal = openInfoModal("翻译", "正在翻译…");
  try {
    const result = await api.aiTranslate(cfg.baseUrl, cfg.apiKey, cfg.model, text, cfg.targetLang);
    modal.setText(result);
  } catch (err) {
    modal.setText(`翻译失败：${errorMessage(err)}`);
  }
}

async function lookupWordAction(): Promise<void> {
  const selected = selectedTextForTools();
  const word = (selected || (activeTab()?.selection?.text ?? "")).split(/\s+/)[0]?.slice(0, 64) || "";
  if (!word) {
    showToast("请先选择要查询的单词");
    return;
  }
  const cfg = aiConfig();
  const modal = openInfoModal(`查词：${word}`, "正在查询…");
  try {
    const result = await api.wordLookup(word, cfg.lookupEndpoint || null);
    const lines = result.entries.map((e) => (e.title ? `${e.title}：${e.explain}` : e.explain));
    modal.setText(lines.length > 0 ? lines.join("\n\n") : "未找到释义");
  } catch (err) {
    modal.setText(`查词失败：${errorMessage(err)}`);
  }
}

function parseGeneratedToc(raw: string): Array<{ title: string; page: number }> {
  let text = raw.trim();
  const fence = /^```(?:json)?\s*([\s\S]*?)\s*```$/i.exec(text);
  if (fence) text = fence[1].trim();
  const parsed = JSON.parse(text) as Array<Record<string, unknown>>;
  if (!Array.isArray(parsed)) return [];
  const items: Array<{ title: string; page: number }> = [];
  for (const item of parsed) {
    const title = String(item.title ?? item.name ?? "").trim();
    const page = Math.trunc(Number(item.page ?? item.pageNo ?? 0));
    if (title && page >= 1) items.push({ title, page });
  }
  return items;
}

async function generateAiTocAction(): Promise<void> {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) {
    showToast("请先打开文档");
    return;
  }
  const cfg = aiConfig();
  if (!cfg.baseUrl) {
    showToast("请先在“工具 → AI 与翻译设置”配置接口");
    openAiSettingsModal();
    return;
  }
  const modal = openInfoModal("AI 生成目录", "正在读取页面文本并请求 AI…");
  const maxPages = Math.min(tab.pageCount, 24);
  const parts: string[] = [];
  let total = 0;
  for (let pageNo = 1; pageNo <= maxPages; pageNo++) {
    const entry = geometryEntry(tab, pageNo) || (await ensureGeometry(tab, pageNo));
    const text = entry.geometry.text.trim();
    if (!text) continue;
    const block = `=== 第 ${pageNo} 页 ===\n${text.slice(0, 1600)}`;
    if (total + block.length > 24000) break;
    parts.push(block);
    total += block.length;
  }
  if (parts.length === 0) {
    modal.setText("文档没有可读取的文本，无法生成目录");
    return;
  }
  try {
    const raw = await api.aiGenerateToc(cfg.baseUrl, cfg.apiKey, cfg.model, parts.join("\n\n"));
    let items: Array<{ title: string; page: number }> = [];
    try {
      items = parseGeneratedToc(raw);
    } catch {
      modal.setText(`AI 返回内容无法解析为目录：\n${raw}`);
      return;
    }
    if (items.length === 0) {
      modal.setText(`AI 没有返回有效目录条目：\n${raw}`);
      return;
    }
    const summary = items.map((it) => `第 ${it.page} 页 · ${it.title}`).join("\n");
    const applyBtn = document.createElement("button");
    applyBtn.type = "button";
    applyBtn.className = "btn";
    applyBtn.textContent = `写入书签（${items.length}）`;
    applyBtn.addEventListener("click", async () => {
      let added = 0;
      for (const it of items) {
        if (it.page < 1 || it.page > tab.pageCount) continue;
        try {
          await api.addBookmark(tab.docId, it.page, it.title);
          added++;
        } catch {
          // skip duplicate or invalid page
        }
      }
      try {
        tab.bookmarks = await api.getBookmarks(tab.docId);
      } catch {
        // ignore reload failure
      }
      renderSidebar();
      applyBtn.disabled = true;
      showToast(`已添加 ${added} 个书签`);
    });
    modal.setText(summary);
    const footer = modalRoot.querySelector<HTMLElement>(".modal .modal-actions");
    footer?.insertBefore(applyBtn, footer.lastElementChild);
  } catch (err) {
    modal.setText(`生成目录失败：${errorMessage(err)}`);
  }
}

async function checkUpdatesAction(): Promise<void> {
  const modal = openInfoModal("检查更新", "正在检查更新…");
  try {
    const info = await api.checkForUpdate(null);
    const lines = [
      `当前版本：${info.currentVersion}`,
      `最新版本：${info.latestVersion}`,
      info.hasUpdate ? "发现新版本。" : "当前已是最新版本。",
    ];
    if (info.notesZh) lines.push("", `更新说明：${info.notesZh}`);
    else if (info.notes) lines.push("", `更新说明：${info.notes}`);
    modal.setText(lines.join("\n"));
    if (!info.hasUpdate) return;
    const downloadBtn = document.createElement("button");
    downloadBtn.type = "button";
    downloadBtn.className = "btn";
    downloadBtn.textContent = "下载更新";
    downloadBtn.addEventListener("click", async () => {
      downloadBtn.disabled = true;
      const filename = `SumatraPDF-Plus-${info.latestVersion}.dmg`;
      try {
        const dest = await api.defaultDownloadPath(filename);
        modal.setText(`正在下载到：\n${dest}`);
        await api.downloadUpdate(info.downloadUrl, dest);
        modal.setText(
          `更新已下载到：\n${dest}\n\n请关闭当前应用后，打开下载的 DMG 手动安装新版本。`,
        );
        showToast("更新下载完成，请手动安装");
      } catch (err) {
        modal.setText(`下载更新失败：${errorMessage(err)}`);
        downloadBtn.disabled = false;
      }
    });
    const footer = modalRoot.querySelector<HTMLElement>(".modal .modal-actions");
    footer?.insertBefore(downloadBtn, footer.lastElementChild);
  } catch (err) {
    modal.setText(`检查更新失败：${errorMessage(err)}`);
  }
}

function openExportImageModal(): void {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) {
    showToast("请先打开文档");
    return;
  }
  const backdrop = document.createElement("div");
  backdrop.className = "modal-backdrop";
  const form = document.createElement("form");
  form.className = "modal wide";
  const title = document.createElement("h2");
  title.textContent = `导出第 ${tab.currentPage} 页为图片`;
  const makeField = (labelText: string, value: string, placeholder = "") => {
    const label = document.createElement("label");
    label.className = "form-field";
    const span = document.createElement("span");
    span.textContent = labelText;
    const input = document.createElement("input");
    input.className = "input";
    input.value = value;
    input.placeholder = placeholder;
    input.autocomplete = "off";
    label.append(span, input);
    form.appendChild(label);
    return input;
  };
  form.appendChild(title);
  const formatSelect = document.createElement("select");
  formatSelect.className = "select";
  for (const [value, label] of [
    ["0", "PNG"],
    ["1", "JPEG"],
    ["2", "TIFF"],
  ]) {
    const opt = document.createElement("option");
    opt.value = value;
    opt.textContent = label;
    formatSelect.appendChild(opt);
  }
  const formatLabel = document.createElement("label");
  formatLabel.className = "form-field";
  const formatSpan = document.createElement("span");
  formatSpan.textContent = "格式";
  formatLabel.append(formatSpan, formatSelect);
  form.appendChild(formatLabel);
  const scaleInput = makeField("缩放倍数（1 = 72dpi）", "2");
  const cropXInput = makeField("裁剪起点 X（页面坐标，可留空）", "");
  const cropYInput = makeField("裁剪起点 Y", "");
  const cropWInput = makeField("裁剪宽度", "");
  const cropHInput = makeField("裁剪高度", "");
  const qualityInput = makeField("JPEG 质量（1-100）", "90");
  const destInput = makeField("保存路径", "");
  const actions = document.createElement("div");
  actions.className = "modal-actions";
  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.className = "btn";
  cancelBtn.textContent = "取消";
  const saveBtn = document.createElement("button");
  saveBtn.type = "submit";
  saveBtn.className = "btn primary";
  saveBtn.textContent = "导出";
  actions.append(cancelBtn, saveBtn);
  form.appendChild(actions);
  backdrop.appendChild(form);
  modalRoot.appendChild(backdrop);
  cancelBtn.addEventListener("click", () => backdrop.remove());
  void (async () => {
    try {
      const ext = formatSelect.value === "1" ? "jpg" : formatSelect.value === "2" ? "tiff" : "png";
      const defaultPath = await api.defaultDownloadPath(`SumatraPDF-Plus-page-${tab.currentPage}.${ext}`);
      if (!destInput.value) destInput.value = defaultPath;
    } catch {
      if (!destInput.value) destInput.value = `/tmp/SumatraPDF-Plus-page-${tab.currentPage}.png`;
    }
  })();
  formatSelect.addEventListener("change", () => {
    if (!destInput.value) return;
    const ext = formatSelect.value === "1" ? "jpg" : formatSelect.value === "2" ? "tiff" : "png";
    destInput.value = destInput.value.replace(/\.(png|jpg|jpeg|tiff)$/i, `.${ext}`);
  });
  form.addEventListener("submit", async (ev) => {
    ev.preventDefault();
    const dest = destInput.value.trim();
    if (!dest) {
      showToast("请填写保存路径");
      return;
    }
    const num = (input: HTMLInputElement, fallback: number) => {
      if (!input.value.trim()) return fallback;
      const v = Number.parseFloat(input.value);
      return Number.isFinite(v) ? v : fallback;
    };
    saveBtn.disabled = true;
    try {
      await api.savePageImage(
        tab.docId,
        tab.currentPage,
        {
          format: Number.parseInt(formatSelect.value, 10) || 0,
          cropX: num(cropXInput, 0),
          cropY: num(cropYInput, 0),
          cropW: num(cropWInput, 0),
          cropH: num(cropHInput, 0),
          scale: num(scaleInput, 2),
          quality: Math.trunc(num(qualityInput, 90)),
        },
        dest,
      );
      backdrop.remove();
      showToast(`已导出到 ${dest}`);
    } catch (err) {
      saveBtn.disabled = false;
      showToast(`导出失败：${errorMessage(err)}`);
    }
  });
  destInput.focus();
  destInput.select();
}

async function viewCrashLogsAction(): Promise<void> {
  const modal = openInfoModal("崩溃日志", "正在读取…");
  try {
    const logs = await api.getCrashLogs();
    if (logs.names.length === 0) {
      modal.setText(`没有崩溃日志。\n日志目录：${logs.dir}`);
      return;
    }
    const names = [...logs.names].reverse();
    const latest = names[0];
    const content = await api.readCrashLog(latest);
    const list = names.slice(0, 20).join("\n");
    modal.setText(
      `日志目录：${logs.dir}\n\n最近的日志：\n${list}\n\n===== ${latest} =====\n${content.slice(0, 64000)}`,
    );
  } catch (err) {
    modal.setText(`读取崩溃日志失败：${errorMessage(err)}`);
  }
}

let ocrModalUpdater: ((text: string) => void) | null = null;
let ocrButtonUpdater: ((text: string) => void) | null = null;

function formatOcrStatus(st: Awaited<ReturnType<typeof api.getOcrStatus>>): string {
  const lines = [
    `模型已就绪：${st.modelsReady ? "是" : "否"}`,
    `ONNX Runtime 已安装：${st.runtimeReady ? "是" : "否"}`,
    `small 模型已就绪：${st.missingCount === 0 ? "是" : "否"}`,
    `待下载文件数：${st.missingCount}`,
    `模型目录：${st.dir}`,
  ];
  if (st.missing) lines.push(`第一个缺失文件：${st.missing}`);
  if (st.error) lines.push(`错误：${st.error}`);
  return lines.join("\n");
}

async function ocrStatusModal(): Promise<void> {
  const modal = openInfoModal("OCR 模型状态", "正在检查…");
  const refresh = async () => {
    try {
      const st = await api.getOcrStatus();
      modal.setText(formatOcrStatus(st));
      if (!st.modelsReady || st.missingCount > 0) addDownloadButton(modal, st.modelsReady ? "下载 small 模型" : "下载 OCR 模型");
    } catch (err) {
      modal.setText(`读取 OCR 状态失败：${errorMessage(err)}`);
    }
  };
  const addDownloadButton = (m: InfoModal, label: string) => {
    const footer = modalRoot.querySelector<HTMLElement>(".modal .modal-actions");
    if (!footer || footer.querySelector('[data-ocr-download="1"]')) return;
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "btn";
    btn.dataset.ocrDownload = "1";
    btn.textContent = label;
    btn.addEventListener("click", async () => {
      btn.disabled = true;
      btn.textContent = "下载中(0%)";
      ocrModalUpdater = (text) => m.setText(text);
      ocrButtonUpdater = (text) => {
        btn.textContent = text;
      };
      try {
        await api.downloadOcrModels();
        showToast("OCR 模型下载完成");
      } catch (err) {
        showToast(`下载 OCR 模型失败：${errorMessage(err)}`);
      } finally {
        ocrModalUpdater = null;
        ocrButtonUpdater = null;
        btn.disabled = false;
        const old = footer.querySelector('[data-ocr-download="1"]');
        old?.remove();
        void refresh();
      }
    });
    footer?.insertBefore(btn, footer.lastElementChild);
  };
  await refresh();
}

async function ocrRecognizePageAction(): Promise<void> {
  const tab = activeTab();
  if (!tab || tab.pageCount <= 0) {
    showToast("请先打开文档");
    return;
  }
  const modal = openInfoModal("OCR 识别", "正在检查 OCR 模型…");
  try {
    const st = await api.getOcrStatus();
    if (!st.modelsReady) {
      modal.setText("正在下载 OCR 模型…");
      ocrModalUpdater = (text) => modal.setText(text);
      try {
        await api.downloadOcrModels();
      } catch (err) {
        modal.setText(`下载 OCR 模型失败：${errorMessage(err)}`);
        return;
      } finally {
        ocrModalUpdater = null;
      }
      modal.setText("正在识别当前页…");
    }
    const lines = await api.ocrPage(tab.docId, tab.currentPage, 2.0);
    if (lines.length === 0) {
      modal.setText("未识别到文字");
      return;
    }
    tab.ocrLines.set(tab.currentPage, lines);
    refreshOverlaysForTab(tab);
    modal.setText(lines.map((l) => l.text).join("\n"));
  } catch (err) {
    const msg = errorMessage(err);
    if (msg.includes("not found") || msg.includes("models") || msg.includes("onnxruntime") || msg.includes("OCR")) {
      modal.setText(`${msg}\n\n可在“工具 → OCR 模型状态”中下载模型。`);
    } else {
      modal.setText(`OCR 失败：${msg}`);
    }
  }
}

function bindUi(): void {
  $("open-btn").addEventListener("click", () => void openPicker());
  $("tts-toggle").addEventListener("click", () => void openTtsBar());
  ttsCloseBtn.addEventListener("click", closeTtsBar);
  ttsStartBtn.addEventListener("click", () => void startReadCurrentPage());
  ttsEdgeCheck.addEventListener("change", renderTtsVoices);
  ttsPauseBtn.addEventListener("click", togglePauseTts);
  ttsStopBtn.addEventListener("click", stopTts);
  mediaPlayBtn.addEventListener("click", () => void startMediaOverlays(0));
  mediaPauseBtn.addEventListener("click", togglePauseMedia);
  mediaStopBtn.addEventListener("click", stopMediaPlayback);
  $("welcome-open").addEventListener("click", () => void openPicker());
  $("recent-clear").addEventListener("click", async () => {
    try {
      await api.recentFilesClear();
      await refreshRecent();
      showToast("已清空最近列表");
    } catch (err) {
      showToast(`清空失败：${errorMessage(err)}`);
    }
  });
  themeBtn.addEventListener("click", () => void toggleTheme());
  navBack.addEventListener("click", () => {
    const tab = activeTab();
    if (!tab || tab.historyIndex <= 0) return;
    tab.historyIndex--;
    navigateToPage(tab, tab.history[tab.historyIndex], false);
  });
  navForward.addEventListener("click", () => {
    const tab = activeTab();
    if (!tab || tab.historyIndex >= tab.history.length - 1) return;
    tab.historyIndex++;
    navigateToPage(tab, tab.history[tab.historyIndex], false);
  });
  zoomLabel.addEventListener("click", () => {
    const tab = activeTab();
    if (!tab) return;
    if (tab.zoomMode === "fit-width") setCustomZoom(1);
    else setFitWidth();
  });
  $("zoom-in").addEventListener("click", () => zoomBy(1.15));
  $("zoom-out").addEventListener("click", () => zoomBy(1 / 1.15));

  document.querySelectorAll<HTMLButtonElement>(".sidebar-tab").forEach((btn) => {
    btn.addEventListener("click", () => updateSidebarView(btn.dataset.view as SidebarView));
  });

  findInput.addEventListener("compositionstart", () => {
    composingSearch = true;
  });
  findInput.addEventListener("compositionend", () => {
    composingSearch = false;
    const tab = activeTab();
    if (tab) void applySearchInput(tab, findInput.value, findCase.checked);
  });
  findInput.addEventListener("input", () => {
    if (composingSearch) return;
    const tab = activeTab();
    if (tab) void applySearchInput(tab, findInput.value, findCase.checked);
  });
  findInput.addEventListener("keydown", (ev) => {
    if (ev.key === "Enter" && !ev.isComposing) {
      ev.preventDefault();
      const tab = activeTab();
      if (tab) gotoSearchHit(tab, ev.shiftKey ? -1 : 1);
    } else if (ev.key === "Escape") {
      closeSearchBar();
      viewer.focus();
    }
  });
  findCase.addEventListener("change", () => {
    const tab = activeTab();
    if (tab) void applySearchInput(tab, findInput.value, findCase.checked);
  });
  $("find-next").addEventListener("click", () => {
    const tab = activeTab();
    if (tab) gotoSearchHit(tab, 1);
  });
  $("find-prev").addEventListener("click", () => {
    const tab = activeTab();
    if (tab) gotoSearchHit(tab, -1);
  });
  $("find-close").addEventListener("click", closeSearchBar);

  viewer.addEventListener("scroll", onViewerScroll, { passive: true });
  viewer.addEventListener("contextmenu", (ev) => showContextMenu(ev));
  pagesEl.addEventListener("contextmenu", (ev) => showContextMenu(ev));
  contextMenu.addEventListener("click", (ev) => {
    const btn = (ev.target as HTMLElement).closest<HTMLButtonElement>(".menu-item");
    if (!btn || btn.disabled) return;
    handleContextAction(btn.dataset.action || "");
  });
  document.addEventListener("pointerdown", (ev) => {
    if (!contextMenu.hidden && !contextMenu.contains(ev.target as Node)) hideContextMenu();
  });
  document.addEventListener("keydown", (ev) => {
    if (ev.key === "Escape") {
      if (!contextMenu.hidden) hideContextMenu();
      else if (!findbar.hidden) {
        closeSearchBar();
        viewer.focus();
      }
    }
  });
  viewer.addEventListener("keydown", (ev) => {
    if (ev.target instanceof HTMLInputElement) return;
    const tab = activeTab();
    if (!tab) return;
    if (ev.key === "PageDown" || ev.key === "ArrowRight" || ev.key === " ") {
      ev.preventDefault();
      navigateToPage(tab, tab.currentPage + 1, true);
    } else if (ev.key === "PageUp" || ev.key === "ArrowLeft") {
      ev.preventDefault();
      navigateToPage(tab, tab.currentPage - 1, true);
    } else if (ev.key === "Home") {
      ev.preventDefault();
      navigateToPage(tab, 1, true);
    } else if (ev.key === "End") {
      ev.preventDefault();
      navigateToPage(tab, tab.pageCount, true);
    }
  });
  window.addEventListener("resize", () => {
    window.clearTimeout(resizeTimer);
    resizeTimer = window.setTimeout(() => {
      void api.persistWindowBounds().catch(() => undefined);
      const tab = activeTab();
      if (!tab) return;
      if (tab.zoomMode === "fit-width") refreshLayout(true);
      else {
        const layout = computeLayout(tab);
        tab.layout = layout;
        pagesEl.style.width = `${layout.containerW}px`;
        for (const slot of activeSlots.values()) {
          slot.el.style.left = `${(layout.containerW - layout.cssW) / 2}px`;
        }
      }
    }, 140);
  });
  window.addEventListener("beforeunload", () => {
    void api.persistWindowBounds().catch(() => undefined);
    void persistWorkspace();
  });
}

async function init(): Promise<void> {
  try {
    state.theme = await api.themeGet();
  } catch {
    state.theme = defaultTheme;
  }
  applyTheme(state.theme);
  try {
    state.sidebarVisible = await api.settingsGetBool("ShowToc");
  } catch {
    state.sidebarVisible = true;
  }
  renderSidebarTabs();
  renderSidebar();
  bindUi();
  updateStatus();
  void api.listenMenuCommand(handleMenuCommand);
  void api.listenOpenFiles((files) => {
    if (files.length > 0) void openPaths(files);
  });
  void api.listenCoreEvent((payload) => {
    handleTtsEvent(payload);
    if (payload.event === 30 && (ocrModalUpdater || ocrButtonUpdater)) {
      const percent = Math.max(0, Math.min(100, payload.arg0));
      const label = payload.arg1 === 2 ? "OCR 模型下载失败" : payload.arg1 === 1 ? "正在校验/完成" : "正在下载";
      ocrModalUpdater?.(`${label}：${percent}%`);
      ocrButtonUpdater?.(`下载中(${percent}%)`);
    }
    const tab = activeTab();
    if (tab && (payload.docId === tab.docId || (payload.path && payload.path === tab.path))) {
      if (payload.event === 1) {
        tab.loading = true;
      } else if (payload.event === 2) {
        tab.loading = false;
      }
      updateStatus();
    }
  });
  let pending: string[] = [];
  try {
    pending = await api.takePendingFiles();
  } catch {
    pending = [];
  }
  if (pending.length > 0) {
    await openPaths(pending);
  } else {
    await restoreSession();
  }
}

void init();
