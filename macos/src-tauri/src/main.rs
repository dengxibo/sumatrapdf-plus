use serde::{Deserialize, Serialize};
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_void};
use std::sync::Mutex;
use tauri::ipc::Response;
use tauri::menu::{AboutMetadata, MenuBuilder, MenuItemBuilder, PredefinedMenuItem, SubmenuBuilder};
use tauri::{Emitter, Manager, State, WindowEvent};

const CORE_OK: i32 = 0;

#[repr(C)]
struct CoreDocMeta {
    page_count: i32,
    password_protected: i32,
    allows_copying: i32,
    title: [c_char; 512],
    author: [c_char; 256],
    subject: [c_char; 256],
    creator: [c_char; 256],
    producer: [c_char; 256],
    file_path: [c_char; 1024],
}

#[repr(C)]
struct CorePageSize {
    width: f32,
    height: f32,
}

#[repr(C)]
struct CoreTile {
    pixels: *mut u8,
    width: i32,
    height: i32,
    stride: i32,
    zoom: f32,
    rotation: i32,
    page_no: i32,
}

#[repr(C)]
struct CoreTocEntry {
    depth: i32,
    page_no: i32,
    id: i32,
    title: *mut c_char,
}

#[repr(C)]
struct CoreToc {
    items: *mut CoreTocEntry,
    count: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Default, Serialize, Deserialize)]
struct CoreRect {
    x: f32,
    y: f32,
    width: f32,
    height: f32,
}

#[repr(C)]
struct CoreCharBox {
    rect: CoreRect,
    byte_offset: i32,
    byte_length: i32,
}

#[repr(C)]
struct CoreTextGeometry {
    text: *mut c_char,
    text_len: i32,
    chars: *mut CoreCharBox,
    char_count: i32,
}

#[repr(C)]
struct CoreBookmark {
    page_no: i32,
    name: *mut c_char,
    page_label: *mut c_char,
}

#[repr(C)]
struct CoreBookmarks {
    items: *mut CoreBookmark,
    count: i32,
}

#[repr(C)]
struct CoreRecentFile {
    path: *mut c_char,
    page_no: i32,
    zoom: [c_char; 64],
    rotation: i32,
    open_count: i32,
    is_pinned: i32,
    favorite_count: i32,
}

#[repr(C)]
struct CoreRecentFiles {
    items: *mut CoreRecentFile,
    count: i32,
}

#[repr(C)]
struct CorePageState {
    page_no: i32,
    zoom: [c_char; 64],
    rotation: i32,
    scroll_x: f32,
    scroll_y: f32,
}

#[repr(C)]
struct CoreSessionTab {
    path: *mut c_char,
    page_no: i32,
    zoom: [c_char; 64],
    rotation: i32,
}

#[repr(C)]
struct CoreSession {
    tabs: *mut CoreSessionTab,
    count: i32,
    active_index: i32,
}

#[repr(C)]
struct CoreThemeInfo {
    name: [c_char; 64],
    is_dark: i32,
    background: u32,
    surface: u32,
    border: u32,
    text: u32,
    secondary_text: u32,
    accent: u32,
    page_background: u32,
    page_text: u32,
}

#[repr(C)]
struct CoreEvent {
    event: i32,
    seq: u32,
    doc_id: i32,
    path: [c_char; 1024],
    arg0: i32,
    arg1: i32,
}

#[repr(C)]
struct CoreMediaOverlayPar {
    index: i32,
    spine_index: i32,
    clip_begin_ms: i32,
    clip_end_ms: i32,
    text_path: *mut c_char,
    text_fragment: *mut c_char,
    audio_path: *mut c_char,
}

#[repr(C)]
struct CoreMediaOverlay {
    items: *mut CoreMediaOverlayPar,
    count: i32,
}

#[repr(C)]
struct CoreHttpResponse {
    status: i32,
    body: *mut c_char,
    body_len: i32,
    error: *mut c_char,
}

#[repr(C)]
struct CoreUpdateInfo {
    has_update: i32,
    current_version: *mut c_char,
    latest_version: *mut c_char,
    download_url: *mut c_char,
    notes: *mut c_char,
    notes_zh: *mut c_char,
}

#[repr(C)]
struct CoreImageSaveOptions {
    format: i32,
    crop_x: f32,
    crop_y: f32,
    crop_w: f32,
    crop_h: f32,
    scale: f32,
    quality: i32,
}

#[repr(C)]
struct CoreCrashLogs {
    dir: *mut c_char,
    names: *mut *mut c_char,
    count: i32,
}

#[repr(C)]
struct CoreOcrStatus {
    models_ready: i32,
    runtime_ready: i32,
    missing_count: i32,
    dir: *mut c_char,
    missing: *mut c_char,
    error: *mut c_char,
}

#[repr(C)]
struct CoreOcrLine {
    rect: CoreRect,
    text: *mut c_char,
}

#[repr(C)]
struct CoreOcrResult {
    lines: *mut CoreOcrLine,
    count: i32,
}

#[repr(C)]
struct CoreAnnotation {
    id: i32,
    page_no: i32,
    annot_type: i32,
    color: u32,
    bounds: CoreRect,
    rects: *mut CoreRect,
    rect_count: i32,
    content: *mut c_char,
    author: *mut c_char,
}

#[repr(C)]
struct CoreAnnotations {
    items: *mut CoreAnnotation,
    count: i32,
}

#[repr(C)]
struct CoreAnnotationCreate {
    page_no: i32,
    annot_type: i32,
    color: u32,
    rects: *const CoreRect,
    rect_count: i32,
    content: *const c_char,
}

extern "C" {
    fn core_init() -> i32;
    fn core_last_error() -> *const c_char;
    fn core_free(ptr: *mut c_void);
    fn core_set_event_callback(
        cb: Option<extern "C" fn(*mut c_void, i32, *const c_void, usize)>,
        ctx: *mut c_void,
    );
    fn doc_open(path: *const c_char, out_doc_id: *mut i32) -> i32;
    fn doc_open_with_password(
        path: *const c_char,
        password: *const c_char,
        out_doc_id: *mut i32,
    ) -> i32;
    fn doc_close(doc_id: i32);
    fn doc_get_meta(doc_id: i32, out: *mut CoreDocMeta) -> i32;
    fn doc_is_loading(doc_id: i32) -> i32;
    fn doc_get_page_count(doc_id: i32, out_page_count: *mut i32) -> i32;
    fn doc_get_page_size(doc_id: i32, page_no: i32, out: *mut CorePageSize) -> i32;
    fn render_tile(
        doc_id: i32,
        page_no: i32,
        zoom: f32,
        rotation: i32,
        x: i32,
        y: i32,
        w: i32,
        h: i32,
        out_tile: *mut CoreTile,
    ) -> i32;
    fn doc_render_thumbnail(
        doc_id: i32,
        page_no: i32,
        max_width: i32,
        out_tile: *mut CoreTile,
    ) -> i32;
    fn core_free_tile(tile: *mut CoreTile);
    fn render_cancel(doc_id: i32) -> i32;
    fn doc_get_toc(doc_id: i32, out_toc: *mut CoreToc) -> i32;
    fn core_free_toc(toc: *mut CoreToc);
    fn doc_get_text_geometry(doc_id: i32, page_no: i32, out: *mut CoreTextGeometry) -> i32;
    fn core_free_text_geometry(geometry: *mut CoreTextGeometry);
    fn doc_get_page_label(doc_id: i32, page_no: i32, out_label: *mut *mut c_char) -> i32;
    fn search_begin(
        doc_id: i32,
        query: *const c_char,
        match_case: i32,
        whole_word: i32,
        forward: i32,
    ) -> i32;
    fn search_next(doc_id: i32, out_page_no: *mut i32, out_rect: *mut CoreRect) -> i32;
    fn search_end(doc_id: i32) -> i32;
    fn settings_load() -> i32;
    fn settings_save() -> i32;
    fn settings_get_int(name: *const c_char, out: *mut i32) -> i32;
    fn settings_get_bool(name: *const c_char, out: *mut i32) -> i32;
    fn settings_get_string(name: *const c_char) -> *mut c_char;
    fn settings_set_int(name: *const c_char, value: i32) -> i32;
    fn settings_set_bool(name: *const c_char, value: i32) -> i32;
    fn settings_set_string(name: *const c_char, value: *const c_char) -> i32;
    fn settings_get_rect(name: *const c_char, out: *mut CoreRect) -> i32;
    fn settings_set_rect(name: *const c_char, x: f32, y: f32, width: f32, height: f32) -> i32;
    fn settings_resolve_font(name: *const c_char) -> *mut c_char;
    fn doc_get_bookmarks(doc_id: i32, out: *mut CoreBookmarks) -> i32;
    fn doc_add_bookmark(doc_id: i32, page_no: i32, name: *const c_char) -> i32;
    fn doc_delete_bookmark(doc_id: i32, page_no: i32) -> i32;
    fn core_free_bookmarks(bookmarks: *mut CoreBookmarks);
    fn doc_get_saved_state(doc_id: i32, out: *mut CorePageState) -> i32;
    fn doc_save_state(doc_id: i32, state: *const CorePageState) -> i32;
    fn core_free_recent_files(files: *mut CoreRecentFiles);
    fn core_free_session(session: *mut CoreSession);
    #[link_name = "recent_files_get"]
    fn c_recent_files_get(out: *mut CoreRecentFiles) -> i32;
    #[link_name = "recent_files_remove"]
    fn c_recent_files_remove(path: *const c_char) -> i32;
    #[link_name = "recent_files_clear"]
    fn c_recent_files_clear() -> i32;
    #[link_name = "session_get"]
    fn c_session_get(out: *mut CoreSession) -> i32;
    fn session_set(tabs: *const CoreSessionTab, count: i32, active_index: i32) -> i32;
    fn theme_set(name: *const c_char) -> i32;
    fn theme_get_info(out: *mut CoreThemeInfo) -> i32;
    fn doc_get_annotations(doc_id: i32, out: *mut CoreAnnotations) -> i32;
    fn core_free_annotations(annotations: *mut CoreAnnotations);
    fn doc_add_annotation(
        doc_id: i32,
        create: *const CoreAnnotationCreate,
        out_annot_id: *mut i32,
    ) -> i32;
    fn doc_update_annotation(doc_id: i32, annot_id: i32, content: *const c_char, color: u32)
        -> i32;
    fn doc_delete_annotation(doc_id: i32, annot_id: i32) -> i32;
    fn doc_has_unsaved_annotations(doc_id: i32) -> i32;
    fn doc_save_annotations(doc_id: i32) -> i32;
    #[link_name = "tts_start"]
    fn c_tts_start(text: *const c_char, voice: *const c_char, rate: f32, prefer_edge: i32) -> i32;
    #[link_name = "tts_pause"]
    fn c_tts_pause() -> i32;
    #[link_name = "tts_resume"]
    fn c_tts_resume() -> i32;
    #[link_name = "tts_stop"]
    fn c_tts_stop() -> i32;
    #[link_name = "tts_get_state"]
    fn c_tts_get_state() -> i32;
    fn tts_get_voices_json() -> *mut c_char;
    fn doc_get_media_overlays(doc_id: i32, out: *mut CoreMediaOverlay) -> i32;
    fn core_free_media_overlays(overlays: *mut CoreMediaOverlay);
    #[link_name = "media_overlay_play"]
    fn c_media_overlay_play(doc_id: i32, par_index: i32, rate: f32) -> i32;
    #[link_name = "media_overlay_pause"]
    fn c_media_overlay_pause() -> i32;
    #[link_name = "media_overlay_resume"]
    fn c_media_overlay_resume() -> i32;
    #[link_name = "media_overlay_stop"]
    fn c_media_overlay_stop() -> i32;
    #[link_name = "media_overlay_get_state"]
    fn c_media_overlay_get_state() -> i32;
    #[link_name = "http_request"]
    fn c_http_request(
        url: *const c_char,
        method: *const c_char,
        headers_json: *const c_char,
        body: *const c_char,
        timeout_ms: i32,
        out: *mut CoreHttpResponse,
    ) -> i32;
    #[link_name = "http_download_file"]
    fn c_http_download_file(
        url: *const c_char,
        dest_path: *const c_char,
        timeout_ms: i32,
        out: *mut CoreHttpResponse,
    ) -> i32;
    fn core_free_http_response(response: *mut CoreHttpResponse);
    #[link_name = "update_check_fetch"]
    fn c_update_check_fetch(
        feed_url: *const c_char,
        current_version: *const c_char,
        out: *mut CoreUpdateInfo,
    ) -> i32;
    fn core_free_update_info(info: *mut CoreUpdateInfo);
    fn core_current_version() -> *mut c_char;
    fn doc_save_page_image(
        doc_id: i32,
        page_no: i32,
        options: *const CoreImageSaveOptions,
        dest_path: *const c_char,
    ) -> i32;
    fn crash_logs_list(out: *mut CoreCrashLogs) -> i32;
    fn core_free_crash_logs(logs: *mut CoreCrashLogs);
    fn crash_logs_read(name: *const c_char) -> *mut c_char;
    fn ocr_get_status(out: *mut CoreOcrStatus) -> i32;
    fn core_free_ocr_status(status: *mut CoreOcrStatus);
    fn ocr_download_models() -> i32;
    fn ocr_recognize_page(doc_id: i32, page_no: i32, scale: f32, out: *mut CoreOcrResult) -> i32;
    fn core_free_ocr_result(result: *mut CoreOcrResult);
}

extern "C" {
    #[link_name = "MacPickFiles"]
    fn macos_pick_files_impl(extensions: *const c_char, multiple: i32) -> *mut c_char;
    #[link_name = "MacFreeString"]
    fn macos_free_string(s: *mut c_char);
}

#[derive(Debug, Serialize)]
struct ApiError {
    code: i32,
    message: String,
}

impl ApiError {
    fn from_rc(rc: i32) -> Self {
        let message = err_text();
        ApiError {
            code: rc,
            message: if message.is_empty() {
                format!("core error {rc}")
            } else {
                message
            },
        }
    }
    fn invalid(message: impl Into<String>) -> Self {
        ApiError {
            code: 1,
            message: message.into(),
        }
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct DocInfo {
    id: i32,
    page_count: i32,
    password_protected: bool,
    allows_copying: bool,
    title: String,
    author: String,
    subject: String,
    creator: String,
    producer: String,
    file_path: String,
}

#[derive(Serialize)]
struct PageSize {
    width: f32,
    height: f32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct TocItem {
    depth: i32,
    page_no: i32,
    title: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct CharBox {
    rect: CoreRect,
    byte_offset: i32,
    byte_length: i32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct TextGeometry {
    text: String,
    chars: Vec<CharBox>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct SearchHit {
    page_no: i32,
    rect: CoreRect,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct Bookmark {
    page_no: i32,
    name: String,
    page_label: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct Annotation {
    id: i32,
    page_no: i32,
    annot_type: i32,
    color: u32,
    bounds: CoreRect,
    rects: Vec<CoreRect>,
    content: String,
    author: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct MediaOverlayPar {
    index: i32,
    spine_index: i32,
    clip_begin_ms: i32,
    clip_end_ms: i32,
    text_path: String,
    text_fragment: String,
    audio_path: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct HttpResult {
    status: i32,
    body: String,
    error: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct UpdateInfo {
    has_update: bool,
    current_version: String,
    latest_version: String,
    download_url: String,
    notes: String,
    notes_zh: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct WordLookupEntry {
    title: String,
    explain: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct WordLookupResult {
    word: String,
    translation: String,
    entries: Vec<WordLookupEntry>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ImageSaveOptions {
    format: i32,
    crop_x: f32,
    crop_y: f32,
    crop_w: f32,
    crop_h: f32,
    scale: f32,
    quality: i32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct CrashLogs {
    dir: String,
    names: Vec<String>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct OcrStatus {
    models_ready: bool,
    runtime_ready: bool,
    missing_count: i32,
    dir: String,
    missing: String,
    error: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct OcrLine {
    rect: CoreRect,
    text: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct RecentFile {
    path: String,
    page_no: i32,
    zoom: String,
    rotation: i32,
    open_count: i32,
    is_pinned: bool,
    favorite_count: i32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct PageState {
    page_no: i32,
    zoom: String,
    rotation: i32,
    scroll_x: f32,
    scroll_y: f32,
}

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
struct SessionTab {
    path: String,
    page_no: i32,
    zoom: String,
    rotation: i32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct SessionInfo {
    tabs: Vec<SessionTab>,
    active_index: i32,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ThemeInfo {
    name: String,
    is_dark: bool,
    background: u32,
    surface: u32,
    border: u32,
    text: u32,
    secondary_text: u32,
    accent: u32,
    page_background: u32,
    page_text: u32,
}

#[derive(Default)]
struct AppState {
    pending_files: Mutex<Vec<String>>,
}

impl AppState {
    fn push_files(&self, files: Vec<String>) {
        if files.is_empty() {
            return;
        }
        if let Ok(mut guard) = self.pending_files.lock() {
            guard.extend(files);
        }
    }
    fn take_files(&self) -> Vec<String> {
        match self.pending_files.lock() {
            Ok(mut guard) => std::mem::take(&mut *guard),
            Err(_) => Vec::new(),
        }
    }
}

fn err_text() -> String {
    unsafe {
        let p = core_last_error();
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

fn c_array_to_string(buf: &[c_char]) -> String {
    let bytes: Vec<u8> = buf
        .iter()
        .take_while(|c| **c != 0)
        .map(|c| *c as u8)
        .collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn c_ptr_to_string(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() }
}

fn copy_zoom(target: &mut [c_char; 64], src: &str) {
    let bytes = src.as_bytes();
    let len = bytes.len().min(63);
    for i in 0..len {
        target[i] = bytes[i] as c_char;
    }
    target[len] = 0;
}

fn make_cstring(s: &str) -> Result<CString, ApiError> {
    CString::new(s).map_err(|_| ApiError::invalid("string contains NUL"))
}

extern "C" fn core_event_callback(ctx: *mut c_void, _event: i32, data: *const c_void, len: usize) {
    if ctx.is_null() || data.is_null() || len < std::mem::size_of::<CoreEvent>() {
        return;
    }
    let ev = unsafe { &*(data as *const CoreEvent) };
    let handle = unsafe { &*(ctx as *const tauri::AppHandle) };
    let payload = serde_json::json!({
        "event": ev.event,
        "seq": ev.seq,
        "docId": ev.doc_id,
        "path": c_array_to_string(&ev.path),
        "arg0": ev.arg0,
        "arg1": ev.arg1,
    });
    let _ = handle.emit("core-event", payload);
}

fn build_menu(app: &tauri::AppHandle) -> tauri::Result<()> {
    let mut version = current_app_version();
    if version.is_empty() {
        version = app.package_info().version.to_string();
    }
    let icon = tauri::image::Image::from_bytes(include_bytes!("../icons/icon.png")).ok();
    let about = PredefinedMenuItem::about(
        app,
        Some("关于 SumatraPDF Plus"),
        Some(AboutMetadata {
            name: Some("SumatraPDF Plus".to_string()),
            version: Some(version.clone()),
            short_version: Some(version),
            icon,
            ..Default::default()
        }),
    )?;
    let quit = PredefinedMenuItem::quit(app, Some("退出 SumatraPDF Plus"))?;
    let app_menu = SubmenuBuilder::new(app, "SumatraPDF Plus")
        .item(&about)
        .separator()
        .item(&quit)
        .build()?;

    let open = MenuItemBuilder::with_id("CmdOpenFile", "打开…")
        .accelerator("Cmd+O")
        .build(app)?;
    let close_tab = MenuItemBuilder::with_id("CmdCloseCurrentDocument", "关闭标签页")
        .accelerator("Cmd+W")
        .build(app)?;
    let file_menu = SubmenuBuilder::new(app, "文件")
        .item(&open)
        .item(&close_tab)
        .build()?;

    let copy = MenuItemBuilder::with_id("CmdCopySelection", "复制")
        .accelerator("Cmd+C")
        .build(app)?;
    let select_all = MenuItemBuilder::with_id("CmdSelectAll", "全选")
        .accelerator("Cmd+A")
        .build(app)?;
    let paste = PredefinedMenuItem::paste(app, Some("粘贴"))?;
    let find = MenuItemBuilder::with_id("CmdFindFirst", "查找…")
        .accelerator("Cmd+F")
        .build(app)?;
    let find_next = MenuItemBuilder::with_id("CmdFindNext", "查找下一个")
        .accelerator("Cmd+G")
        .build(app)?;
    let find_prev = MenuItemBuilder::with_id("CmdFindPrev", "查找上一个")
        .accelerator("Cmd+Shift+G")
        .build(app)?;
    let save_annotations = MenuItemBuilder::with_id("CmdSaveAnnotations", "保存标注")
        .accelerator("Cmd+S")
        .build(app)?;
    let edit_menu = SubmenuBuilder::new(app, "编辑")
        .item(&copy)
        .item(&select_all)
        .item(&paste)
        .separator()
        .item(&find)
        .item(&find_next)
        .item(&find_prev)
        .separator()
        .item(&save_annotations)
        .build()?;

    let sidebar = MenuItemBuilder::with_id("CmdToggleTableOfContents", "显示侧栏")
        .accelerator("Cmd+B")
        .build(app)?;
    let bookmark_add = MenuItemBuilder::with_id("CmdFavoriteAdd", "添加书签")
        .accelerator("Cmd+D")
        .build(app)?;
    let bookmark_del = MenuItemBuilder::with_id("CmdFavoriteDel", "删除书签")
        .accelerator("Cmd+Shift+D")
        .build(app)?;
    let theme_toggle = MenuItemBuilder::with_id("CmdToggleLightDarkTheme", "切换深色/浅色")
        .accelerator("Cmd+Shift+T")
        .build(app)?;
    let zoom_out = MenuItemBuilder::with_id("CmdZoomOut", "缩小")
        .accelerator("Cmd+-")
        .build(app)?;
    let zoom_in = MenuItemBuilder::with_id("CmdZoomIn", "放大")
        .accelerator("Cmd+=")
        .build(app)?;
    let actual = MenuItemBuilder::with_id("CmdZoomActualSize", "实际大小")
        .accelerator("Cmd+1")
        .build(app)?;
    let fit_width = MenuItemBuilder::with_id("CmdZoomFitWidth", "适合宽度")
        .accelerator("Cmd+2")
        .build(app)?;
    let rot_left = MenuItemBuilder::with_id("CmdRotateLeft", "向左旋转")
        .accelerator("Cmd+Shift+L")
        .build(app)?;
    let rot_right = MenuItemBuilder::with_id("CmdRotateRight", "向右旋转")
        .accelerator("Cmd+Shift+R")
        .build(app)?;
    let read_aloud = MenuItemBuilder::with_id("CmdToggleReadAloud", "朗读本页 / 停止朗读")
        .accelerator("Cmd+Shift+V")
        .build(app)?;
    let view_menu = SubmenuBuilder::new(app, "查看")
        .item(&sidebar)
        .item(&bookmark_add)
        .item(&bookmark_del)
        .item(&read_aloud)
        .separator()
        .item(&theme_toggle)
        .separator()
        .item(&zoom_in)
        .item(&zoom_out)
        .item(&actual)
        .item(&fit_width)
        .separator()
        .item(&rot_left)
        .item(&rot_right)
        .build()?;

    let translate = MenuItemBuilder::with_id("CmdTranslateSelection", "翻译选中文本")
        .accelerator("Cmd+Shift+T")
        .build(app)?;
    let word_lookup = MenuItemBuilder::with_id("CmdWordLookup", "查词").build(app)?;
    let ai_toc = MenuItemBuilder::with_id("CmdAiGenerateToc", "AI 生成目录").build(app)?;
    let ai_settings = MenuItemBuilder::with_id("CmdAiSettings", "AI 与翻译设置…").build(app)?;
    let check_update = MenuItemBuilder::with_id("CmdCheckForUpdates", "检查更新…").build(app)?;
    let export_image_item =
        MenuItemBuilder::with_id("CmdExportPageImage", "导出当前页为图片…").build(app)?;
    let ocr_page_item = MenuItemBuilder::with_id("CmdOcrPage", "OCR 识别当前页").build(app)?;
    let ocr_status_item = MenuItemBuilder::with_id("CmdOcrStatus", "OCR 模型状态…").build(app)?;
    let crash_logs_item =
        MenuItemBuilder::with_id("CmdViewCrashLogs", "查看崩溃日志…").build(app)?;
    let tools_menu = SubmenuBuilder::new(app, "工具")
        .item(&translate)
        .item(&word_lookup)
        .item(&ai_toc)
        .separator()
        .item(&export_image_item)
        .item(&ocr_page_item)
        .item(&ocr_status_item)
        .separator()
        .item(&ai_settings)
        .separator()
        .item(&crash_logs_item)
        .item(&check_update)
        .build()?;

    let menu = MenuBuilder::new(app)
        .item(&app_menu)
        .item(&file_menu)
        .item(&edit_menu)
        .item(&view_menu)
        .item(&tools_menu)
        .build()?;
    app.set_menu(menu)?;
    Ok(())
}

#[tauri::command]
fn pick_files(extensions: Option<String>, multiple: bool) -> Vec<String> {
    let ext = extensions.unwrap_or_else(|| {
        [
            "pdf", "ofd", "xps", "oxps", "epub", "mobi", "azw3", "fb2", "cbz", "cbr", "djvu", "chm",
            "txt", "md", "png", "jpg", "jpeg", "gif", "bmp", "tif", "tiff", "webp", "svg", "html",
            "htm",
        ]
        .join(",")
    });
    let Ok(c_ext) = CString::new(ext) else {
        return Vec::new();
    };
    unsafe {
        let ptr = macos_pick_files_impl(c_ext.as_ptr(), if multiple { 1 } else { 0 });
        if ptr.is_null() {
            return Vec::new();
        }
        let joined = c_ptr_to_string(ptr);
        macos_free_string(ptr);
        joined
            .lines()
            .filter(|l| !l.is_empty())
            .map(|l| l.to_string())
            .collect()
    }
}

#[tauri::command]
fn take_pending_files(state: State<'_, AppState>) -> Vec<String> {
    state.take_files()
}

#[tauri::command]
fn open_document(path: String, password: Option<String>) -> Result<DocInfo, ApiError> {
    let cpath = make_cstring(&path)?;
    let mut doc_id = 0i32;
    let rc = match password {
        Some(pwd) if !pwd.is_empty() => {
            let cpwd = make_cstring(&pwd)?;
            unsafe { doc_open_with_password(cpath.as_ptr(), cpwd.as_ptr(), &mut doc_id) }
        }
        _ => unsafe { doc_open(cpath.as_ptr(), &mut doc_id) },
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut meta: CoreDocMeta = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_meta(doc_id, &mut meta) };
    if rc != CORE_OK {
        unsafe { doc_close(doc_id) };
        return Err(ApiError::from_rc(rc));
    }
    Ok(DocInfo {
        id: doc_id,
        page_count: meta.page_count,
        password_protected: meta.password_protected != 0,
        allows_copying: meta.allows_copying != 0,
        title: c_array_to_string(&meta.title),
        author: c_array_to_string(&meta.author),
        subject: c_array_to_string(&meta.subject),
        creator: c_array_to_string(&meta.creator),
        producer: c_array_to_string(&meta.producer),
        file_path: c_array_to_string(&meta.file_path),
    })
}

#[tauri::command]
fn close_document(doc_id: i32) {
    unsafe { doc_close(doc_id) };
}

#[tauri::command]
fn is_loading(doc_id: i32) -> bool {
    unsafe { doc_is_loading(doc_id) > 0 }
}

#[tauri::command]
fn get_page_count(doc_id: i32) -> Result<i32, ApiError> {
    let mut count = 0i32;
    let rc = unsafe { doc_get_page_count(doc_id, &mut count) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(count)
}

#[tauri::command]
fn get_page_size(doc_id: i32, page_no: i32) -> Result<PageSize, ApiError> {
    let mut size = CorePageSize {
        width: 0.0,
        height: 0.0,
    };
    let rc = unsafe { doc_get_page_size(doc_id, page_no, &mut size) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(PageSize {
        width: size.width,
        height: size.height,
    })
}

fn encode_tile(mut tile: CoreTile) -> Result<Response, ApiError> {
    if tile.pixels.is_null() || tile.width <= 0 || tile.height <= 0 {
        unsafe { core_free_tile(&mut tile) };
        return Err(ApiError::from_rc(7));
    }
    let w = tile.width as usize;
    let h = tile.height as usize;
    let stride = tile.stride as usize;
    let len = stride * h;
    let mut out = Vec::with_capacity(16 + w * h * 4);
    out.extend_from_slice(b"TILE");
    out.extend_from_slice(&tile.width.to_le_bytes());
    out.extend_from_slice(&tile.height.to_le_bytes());
    out.extend_from_slice(&(w * 4).to_le_bytes());
    let pixels = unsafe { std::slice::from_raw_parts(tile.pixels, len) };
    for y in 0..h {
        let row = &pixels[y * stride..y * stride + w * 4];
        for x in 0..w {
            let s = x * 4;
            out.push(row[s + 2]);
            out.push(row[s + 1]);
            out.push(row[s]);
            out.push(255);
        }
    }
    unsafe { core_free_tile(&mut tile) };
    Ok(Response::new(out))
}

#[tauri::command]
fn render_page_tile(
    doc_id: i32,
    page_no: i32,
    zoom: f32,
    rotation: Option<i32>,
) -> Result<Response, ApiError> {
    let mut tile: CoreTile = unsafe { std::mem::zeroed() };
    let rc = unsafe {
        render_tile(
            doc_id,
            page_no,
            zoom,
            rotation.unwrap_or(0),
            0,
            0,
            0,
            0,
            &mut tile,
        )
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    encode_tile(tile)
}

#[tauri::command]
fn render_thumbnail(doc_id: i32, page_no: i32, max_width: i32) -> Result<Response, ApiError> {
    let mut tile: CoreTile = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_render_thumbnail(doc_id, page_no, max_width, &mut tile) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    encode_tile(tile)
}

#[tauri::command]
fn cancel_render(doc_id: i32) -> i32 {
    unsafe { render_cancel(doc_id) }
}

#[tauri::command]
fn get_toc(doc_id: i32) -> Result<Vec<TocItem>, ApiError> {
    let mut toc: CoreToc = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_toc(doc_id, &mut toc) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut items = Vec::new();
    if !toc.items.is_null() && toc.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(toc.items, toc.count as usize) };
        for it in slice {
            items.push(TocItem {
                depth: it.depth,
                page_no: it.page_no,
                title: c_ptr_to_string(it.title),
            });
        }
    }
    unsafe { core_free_toc(&mut toc) };
    Ok(items)
}

#[tauri::command]
fn get_text_geometry(doc_id: i32, page_no: i32) -> Result<TextGeometry, ApiError> {
    let mut geo: CoreTextGeometry = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_text_geometry(doc_id, page_no, &mut geo) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let text = if geo.text.is_null() || geo.text_len <= 0 {
        String::new()
    } else {
        let bytes =
            unsafe { std::slice::from_raw_parts(geo.text as *const u8, geo.text_len as usize) };
        String::from_utf8_lossy(bytes).into_owned()
    };
    let mut chars = Vec::new();
    if !geo.chars.is_null() && geo.char_count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(geo.chars, geo.char_count as usize) };
        chars.reserve(slice.len());
        for c in slice {
            chars.push(CharBox {
                rect: c.rect,
                byte_offset: c.byte_offset,
                byte_length: c.byte_length,
            });
        }
    }
    unsafe { core_free_text_geometry(&mut geo) };
    Ok(TextGeometry { text, chars })
}

#[tauri::command]
fn get_page_label(doc_id: i32, page_no: i32) -> Result<String, ApiError> {
    let mut ptr: *mut c_char = std::ptr::null_mut();
    let rc = unsafe { doc_get_page_label(doc_id, page_no, &mut ptr) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let label = c_ptr_to_string(ptr);
    if !ptr.is_null() {
        unsafe { core_free(ptr as *mut c_void) };
    }
    Ok(label)
}

#[tauri::command]
async fn search_all(
    doc_id: i32,
    query: String,
    match_case: bool,
    whole_word: bool,
) -> Result<Vec<SearchHit>, ApiError> {
    if query.is_empty() {
        return Ok(Vec::new());
    }
    let cquery = make_cstring(&query)?;
    let rc = unsafe {
        search_begin(
            doc_id,
            cquery.as_ptr(),
            if match_case { 1 } else { 0 },
            if whole_word { 1 } else { 0 },
            1,
        )
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut hits = Vec::new();
    loop {
        let mut page_no = 0i32;
        let mut rect = CoreRect::default();
        let rc = unsafe { search_next(doc_id, &mut page_no, &mut rect) };
        if rc != CORE_OK {
            break;
        }
        hits.push(SearchHit { page_no, rect });
        if hits.len() >= 2000 {
            break;
        }
    }
    unsafe { search_end(doc_id) };
    Ok(hits)
}

#[tauri::command]
fn get_bookmarks(doc_id: i32) -> Result<Vec<Bookmark>, ApiError> {
    let mut bm: CoreBookmarks = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_bookmarks(doc_id, &mut bm) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut items = Vec::new();
    if !bm.items.is_null() && bm.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(bm.items, bm.count as usize) };
        for b in slice {
            items.push(Bookmark {
                page_no: b.page_no,
                name: c_ptr_to_string(b.name),
                page_label: c_ptr_to_string(b.page_label),
            });
        }
    }
    unsafe { core_free_bookmarks(&mut bm) };
    Ok(items)
}

#[tauri::command]
fn add_bookmark(doc_id: i32, page_no: i32, name: String) -> Result<(), ApiError> {
    let cname = make_cstring(&name)?;
    let rc = unsafe { doc_add_bookmark(doc_id, page_no, cname.as_ptr()) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn get_annotations(doc_id: i32) -> Result<Vec<Annotation>, ApiError> {
    let mut raw: CoreAnnotations = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_annotations(doc_id, &mut raw) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut items = Vec::new();
    if !raw.items.is_null() && raw.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(raw.items, raw.count as usize) };
        for a in slice {
            let mut rects = Vec::new();
            if !a.rects.is_null() && a.rect_count > 0 {
                rects =
                    unsafe { std::slice::from_raw_parts(a.rects, a.rect_count as usize) }.to_vec();
            }
            items.push(Annotation {
                id: a.id,
                page_no: a.page_no,
                annot_type: a.annot_type,
                color: a.color,
                bounds: a.bounds,
                rects,
                content: c_ptr_to_string(a.content),
                author: c_ptr_to_string(a.author),
            });
        }
    }
    unsafe { core_free_annotations(&mut raw) };
    Ok(items)
}

#[tauri::command]
fn add_annotation(
    doc_id: i32,
    page_no: i32,
    annot_type: i32,
    color: Option<u32>,
    rects: Vec<CoreRect>,
    content: Option<String>,
) -> Result<i32, ApiError> {
    let ccontent = make_cstring(content.as_deref().unwrap_or(""))?;
    let create = CoreAnnotationCreate {
        page_no,
        annot_type,
        color: color.unwrap_or(0xFFFF_FFFF),
        rects: if rects.is_empty() {
            std::ptr::null()
        } else {
            rects.as_ptr()
        },
        rect_count: rects.len() as i32,
        content: ccontent.as_ptr(),
    };
    let mut annot_id = 0i32;
    let rc = unsafe { doc_add_annotation(doc_id, &create, &mut annot_id) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(annot_id)
}

#[tauri::command]
fn update_annotation(
    doc_id: i32,
    annot_id: i32,
    content: Option<String>,
    color: Option<u32>,
) -> Result<(), ApiError> {
    let ccontent = match &content {
        Some(text) => Some(make_cstring(text)?),
        None => None,
    };
    let content_ptr = match &ccontent {
        Some(c) => c.as_ptr(),
        None => std::ptr::null(),
    };
    let rc = unsafe {
        doc_update_annotation(doc_id, annot_id, content_ptr, color.unwrap_or(0xFFFF_FFFF))
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn delete_annotation(doc_id: i32, annot_id: i32) -> Result<(), ApiError> {
    let rc = unsafe { doc_delete_annotation(doc_id, annot_id) };
    if rc != CORE_OK && rc != 2 {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn has_unsaved_annotations(doc_id: i32) -> bool {
    unsafe { doc_has_unsaved_annotations(doc_id) > 0 }
}

#[tauri::command]
fn save_annotations(doc_id: i32) -> Result<(), ApiError> {
    let rc = unsafe { doc_save_annotations(doc_id) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn tts_start(text: String, voice: String, rate: f32, prefer_edge: bool) -> Result<(), ApiError> {
    let ctext = make_cstring(&text)?;
    let cvoice = make_cstring(&voice)?;
    let rc = unsafe { c_tts_start(ctext.as_ptr(), cvoice.as_ptr(), rate, prefer_edge as i32) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn tts_pause() -> Result<(), ApiError> {
    let rc = unsafe { c_tts_pause() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn tts_resume() -> Result<(), ApiError> {
    let rc = unsafe { c_tts_resume() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn tts_stop() -> Result<(), ApiError> {
    let rc = unsafe { c_tts_stop() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn tts_get_state() -> i32 {
    unsafe { c_tts_get_state() }
}

#[tauri::command]
fn tts_voices() -> String {
    let ptr = unsafe { tts_get_voices_json() };
    if ptr.is_null() {
        return "[]".to_string();
    }
    let text = c_ptr_to_string(ptr);
    unsafe { core_free(ptr as *mut c_void) };
    text
}

#[tauri::command]
fn get_media_overlays(doc_id: i32) -> Result<Vec<MediaOverlayPar>, ApiError> {
    let mut raw: CoreMediaOverlay = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_media_overlays(doc_id, &mut raw) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut items = Vec::new();
    if !raw.items.is_null() && raw.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(raw.items, raw.count as usize) };
        for p in slice {
            items.push(MediaOverlayPar {
                index: p.index,
                spine_index: p.spine_index,
                clip_begin_ms: p.clip_begin_ms,
                clip_end_ms: p.clip_end_ms,
                text_path: c_ptr_to_string(p.text_path),
                text_fragment: c_ptr_to_string(p.text_fragment),
                audio_path: c_ptr_to_string(p.audio_path),
            });
        }
    }
    unsafe { core_free_media_overlays(&mut raw) };
    Ok(items)
}

#[tauri::command]
fn media_overlay_play(doc_id: i32, par_index: i32, rate: f32) -> Result<(), ApiError> {
    let rc = unsafe { c_media_overlay_play(doc_id, par_index, rate) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn media_overlay_pause() -> Result<(), ApiError> {
    let rc = unsafe { c_media_overlay_pause() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn media_overlay_resume() -> Result<(), ApiError> {
    let rc = unsafe { c_media_overlay_resume() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn media_overlay_stop() -> Result<(), ApiError> {
    let rc = unsafe { c_media_overlay_stop() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn media_overlay_state() -> i32 {
    unsafe { c_media_overlay_get_state() }
}

fn c_http_call(
    url: &str,
    method: &str,
    headers: Option<&serde_json::Value>,
    body: Option<&str>,
    timeout_ms: i32,
) -> Result<HttpResult, ApiError> {
    let curl = make_cstring(url)?;
    let cmethod = make_cstring(method)?;
    let headers_text = headers.map(|h| h.to_string());
    let cheaders = match &headers_text {
        Some(value) => Some(make_cstring(value)?),
        None => None,
    };
    let cbody = match body {
        Some(value) => Some(make_cstring(value)?),
        None => None,
    };
    let mut raw: CoreHttpResponse = unsafe { std::mem::zeroed() };
    let rc = unsafe {
        c_http_request(
            curl.as_ptr(),
            cmethod.as_ptr(),
            cheaders.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            cbody.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            timeout_ms,
            &mut raw,
        )
    };
    let status = raw.status;
    let body_text = if raw.body.is_null() {
        String::new()
    } else {
        c_ptr_to_string(raw.body)
    };
    let error_text = if raw.error.is_null() {
        String::new()
    } else {
        c_ptr_to_string(raw.error)
    };
    unsafe { core_free_http_response(&mut raw) };
    if rc != CORE_OK {
        return Err(ApiError {
            code: rc,
            message: if error_text.is_empty() {
                format!("http request failed ({rc})")
            } else {
                error_text
            },
        });
    }
    Ok(HttpResult {
        status,
        body: body_text,
        error: error_text,
    })
}

#[tauri::command]
fn http_fetch(
    url: String,
    method: Option<String>,
    headers: Option<serde_json::Value>,
    body: Option<String>,
    timeout_ms: Option<i32>,
) -> Result<HttpResult, ApiError> {
    c_http_call(
        &url,
        method.as_deref().unwrap_or("GET"),
        headers.as_ref(),
        body.as_deref(),
        timeout_ms.unwrap_or(15000),
    )
}

fn ai_chat_impl(
    base_url: &str,
    api_key: &str,
    model: &str,
    system_prompt: Option<&str>,
    user_prompt: &str,
    timeout_ms: i32,
) -> Result<String, ApiError> {
    let base = base_url.trim().trim_end_matches('/');
    if base.is_empty() {
        return Err(ApiError::invalid("未配置 AI 接口地址"));
    }
    let endpoint = if base.ends_with("/chat/completions") {
        base.to_string()
    } else {
        format!("{base}/chat/completions")
    };
    let model_name = if model.trim().is_empty() {
        "gpt-4o-mini"
    } else {
        model.trim()
    };
    let mut messages = Vec::new();
    if let Some(system) = system_prompt {
        if !system.trim().is_empty() {
            messages.push(serde_json::json!({"role": "system", "content": system}));
        }
    }
    messages.push(serde_json::json!({"role": "user", "content": user_prompt}));
    let payload = serde_json::json!({
        "model": model_name,
        "messages": messages,
        "temperature": 0.2,
        "stream": false,
    });
    let mut headers = serde_json::Map::new();
    headers.insert(
        "Content-Type".to_string(),
        serde_json::Value::String("application/json".to_string()),
    );
    if !api_key.trim().is_empty() {
        headers.insert(
            "Authorization".to_string(),
            serde_json::Value::String(format!("Bearer {}", api_key.trim())),
        );
    }
    let header_value = serde_json::Value::Object(headers);
    let body_text = payload.to_string();
    let resp = c_http_call(
        &endpoint,
        "POST",
        Some(&header_value),
        Some(&body_text),
        timeout_ms,
    )?;
    if resp.status < 200 || resp.status >= 300 {
        let message = serde_json::from_str::<serde_json::Value>(&resp.body)
            .ok()
            .and_then(|v| {
                v.pointer("/error/message")
                    .and_then(|m| m.as_str().map(|s| s.to_string()))
                    .or_else(|| {
                        v.get("message")
                            .and_then(|m| m.as_str().map(|s| s.to_string()))
                    })
            })
            .unwrap_or_else(|| {
                if resp.body.trim().is_empty() {
                    format!("AI 接口返回 HTTP {}", resp.status)
                } else {
                    format!("AI 接口返回 HTTP {}：{}", resp.status, resp.body.trim())
                }
            });
        return Err(ApiError { code: 1, message });
    }
    let value: serde_json::Value = serde_json::from_str(&resp.body)
        .map_err(|e| ApiError::invalid(format!("AI 响应解析失败：{e}")))?;
    let content = value
        .pointer("/choices/0/message/content")
        .and_then(|c| c.as_str())
        .map(|s| s.trim().to_string());
    match content {
        Some(text) if !text.is_empty() => Ok(text),
        _ => Err(ApiError::invalid("AI 响应缺少内容")),
    }
}

#[tauri::command]
fn ai_chat(
    base_url: String,
    api_key: String,
    model: String,
    system_prompt: Option<String>,
    user_prompt: String,
    timeout_ms: Option<i32>,
) -> Result<String, ApiError> {
    ai_chat_impl(
        &base_url,
        &api_key,
        &model,
        system_prompt.as_deref(),
        &user_prompt,
        timeout_ms.unwrap_or(60000),
    )
}

#[tauri::command]
fn ai_test_connection(
    base_url: String,
    api_key: String,
    model: String,
) -> Result<String, ApiError> {
    let reply = ai_chat_impl(
        &base_url,
        &api_key,
        &model,
        Some("你是连接测试助手。"),
        "请只回复 OK",
        20000,
    )?;
    Ok(reply)
}

#[tauri::command]
fn ai_translate(
    base_url: String,
    api_key: String,
    model: String,
    text: String,
    target_lang: String,
) -> Result<String, ApiError> {
    if text.trim().is_empty() {
        return Err(ApiError::invalid("没有可翻译的文本"));
    }
    let target = if target_lang.trim().is_empty() {
        "简体中文"
    } else {
        target_lang.trim()
    };
    let system = format!(
        "你是专业翻译。把用户提供的文本准确翻译成{target}，只输出译文，保留段落和必要的术语。"
    );
    ai_chat_impl(
        &base_url,
        &api_key,
        &model,
        Some(system.as_str()),
        &text,
        60000,
    )
}

#[tauri::command]
fn ai_generate_toc(
    base_url: String,
    api_key: String,
    model: String,
    pages_text: String,
) -> Result<String, ApiError> {
    if pages_text.trim().is_empty() {
        return Err(ApiError::invalid("没有可用于生成目录的页面文本"));
    }
    let system = "你是电子书目录整理助手。根据用户提供的页面文本识别章节标题和起始页码，只返回 JSON 数组，每项包含 title（章节标题）和 page（页码，整数，从 1 开始）。不要输出解释或 Markdown 代码块。";
    ai_chat_impl(
        &base_url,
        &api_key,
        &model,
        Some(system),
        &pages_text,
        90000,
    )
}

fn percent_encode(input: &str) -> String {
    let mut out = String::new();
    for b in input.bytes() {
        if b.is_ascii_alphanumeric() || b == b'-' || b == b'_' || b == b'.' || b == b'~' {
            out.push(b as char);
        } else {
            out.push_str(&format!("%{:02X}", b));
        }
    }
    out
}

#[tauri::command]
fn word_lookup(word: String, endpoint: Option<String>) -> Result<WordLookupResult, ApiError> {
    let query = word.trim();
    if query.is_empty() {
        return Err(ApiError::invalid("没有可查询的单词"));
    }
    let base = endpoint
        .filter(|e| !e.trim().is_empty())
        .unwrap_or_else(|| "https://dict.youdao.com/suggest".to_string());
    let sep = if base.contains('?') { '&' } else { '?' };
    let url = format!(
        "{}{}num=5&doctype=json&q={}",
        base,
        sep,
        percent_encode(query)
    );
    let resp = c_http_call(&url, "GET", None, None, 15000)?;
    if resp.status < 200 || resp.status >= 300 {
        return Err(ApiError::invalid(format!(
            "词典接口返回 HTTP {}",
            resp.status
        )));
    }
    let value: serde_json::Value = serde_json::from_str(&resp.body)
        .map_err(|e| ApiError::invalid(format!("词典响应解析失败：{e}")))?;
    let mut entries = Vec::new();
    if let Some(list) = value.pointer("/data/entries").and_then(|v| v.as_array()) {
        for item in list {
            let title = item
                .get("entry")
                .and_then(|v| v.as_str())
                .or_else(|| item.get("title").and_then(|v| v.as_str()))
                .unwrap_or("")
                .to_string();
            let explain = item
                .get("explain")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            if !title.is_empty() || !explain.is_empty() {
                entries.push(WordLookupEntry { title, explain });
            }
        }
    }
    let translation = entries
        .first()
        .map(|e| e.explain.clone())
        .unwrap_or_default();
    Ok(WordLookupResult {
        word: query.to_string(),
        translation,
        entries,
    })
}

#[tauri::command]
fn current_app_version() -> String {
    let ptr = unsafe { core_current_version() };
    if ptr.is_null() {
        return String::new();
    }
    let text = c_ptr_to_string(ptr);
    unsafe { core_free(ptr as *mut c_void) };
    text
}

#[tauri::command]
fn check_for_update(feed_url: Option<String>) -> Result<UpdateInfo, ApiError> {
    let cfeed = match &feed_url {
        Some(url) if !url.trim().is_empty() => Some(make_cstring(url)?),
        _ => None,
    };
    let mut raw: CoreUpdateInfo = unsafe { std::mem::zeroed() };
    let rc = unsafe {
        c_update_check_fetch(
            cfeed.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            std::ptr::null(),
            &mut raw,
        )
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let info = UpdateInfo {
        has_update: raw.has_update != 0,
        current_version: c_ptr_to_string(raw.current_version),
        latest_version: c_ptr_to_string(raw.latest_version),
        download_url: c_ptr_to_string(raw.download_url),
        notes: c_ptr_to_string(raw.notes),
        notes_zh: c_ptr_to_string(raw.notes_zh),
    };
    unsafe { core_free_update_info(&mut raw) };
    Ok(info)
}

#[tauri::command]
fn save_page_image(
    doc_id: i32,
    page_no: i32,
    options: ImageSaveOptions,
    dest_path: String,
) -> Result<(), ApiError> {
    let cdest = make_cstring(&dest_path)?;
    let opts = CoreImageSaveOptions {
        format: options.format,
        crop_x: options.crop_x,
        crop_y: options.crop_y,
        crop_w: options.crop_w,
        crop_h: options.crop_h,
        scale: options.scale,
        quality: options.quality,
    };
    let rc = unsafe { doc_save_page_image(doc_id, page_no, &opts, cdest.as_ptr()) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn get_crash_logs() -> Result<CrashLogs, ApiError> {
    let mut raw: CoreCrashLogs = unsafe { std::mem::zeroed() };
    let rc = unsafe { crash_logs_list(&mut raw) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut names = Vec::new();
    if !raw.names.is_null() && raw.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(raw.names, raw.count as usize) };
        for name in slice {
            names.push(c_ptr_to_string(*name));
        }
    }
    let dir = c_ptr_to_string(raw.dir);
    unsafe { core_free_crash_logs(&mut raw) };
    Ok(CrashLogs { dir, names })
}

#[tauri::command]
fn read_crash_log(name: String) -> String {
    let Ok(cname) = make_cstring(&name) else {
        return String::new();
    };
    let ptr = unsafe { crash_logs_read(cname.as_ptr()) };
    if ptr.is_null() {
        return String::new();
    }
    let text = c_ptr_to_string(ptr);
    unsafe { core_free(ptr as *mut c_void) };
    text
}

#[tauri::command]
fn get_ocr_status() -> Result<OcrStatus, ApiError> {
    let mut raw: CoreOcrStatus = unsafe { std::mem::zeroed() };
    let rc = unsafe { ocr_get_status(&mut raw) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let status = OcrStatus {
        models_ready: raw.models_ready != 0,
        runtime_ready: raw.runtime_ready != 0,
        missing_count: raw.missing_count,
        dir: c_ptr_to_string(raw.dir),
        missing: c_ptr_to_string(raw.missing),
        error: c_ptr_to_string(raw.error),
    };
    unsafe { core_free_ocr_status(&mut raw) };
    Ok(status)
}

#[tauri::command]
fn download_ocr_models() -> Result<(), ApiError> {
    let rc = unsafe { ocr_download_models() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn ocr_page(doc_id: i32, page_no: i32, scale: f32) -> Result<Vec<OcrLine>, ApiError> {
    let mut raw: CoreOcrResult = unsafe { std::mem::zeroed() };
    let rc = unsafe { ocr_recognize_page(doc_id, page_no, scale, &mut raw) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut lines = Vec::new();
    if !raw.lines.is_null() && raw.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(raw.lines, raw.count as usize) };
        for line in slice {
            lines.push(OcrLine {
                rect: line.rect,
                text: c_ptr_to_string(line.text),
            });
        }
    }
    unsafe { core_free_ocr_result(&mut raw) };
    Ok(lines)
}

#[tauri::command]
fn default_download_path(filename: String) -> String {
    let clean: String = filename
        .chars()
        .filter(|c| !matches!(c, '/' | '\\' | ':' | '\0'))
        .collect();
    let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".to_string());
    format!("{home}/Downloads/{clean}")
}

#[tauri::command]
fn download_update_once(url: &str, dest_path: &str) -> Result<(), ApiError> {
    let curl = make_cstring(url)?;
    let cdest = make_cstring(dest_path)?;
    let mut raw: CoreHttpResponse = unsafe { std::mem::zeroed() };
    let rc = unsafe { c_http_download_file(curl.as_ptr(), cdest.as_ptr(), 120000, &mut raw) };
    let status = raw.status;
    let error_text = if raw.error.is_null() {
        String::new()
    } else {
        c_ptr_to_string(raw.error)
    };
    unsafe { core_free_http_response(&mut raw) };
    if rc != CORE_OK {
        return Err(ApiError {
            code: rc,
            message: if error_text.is_empty() {
                "下载更新失败".to_string()
            } else {
                error_text
            },
        });
    }
    if status != 200 {
        return Err(ApiError::invalid(format!("下载更新返回 HTTP {status}")));
    }
    Ok(())
}

#[tauri::command]
fn download_update(url: String, dest_path: String) -> Result<(), ApiError> {
    match download_update_once(&url, &dest_path) {
        Ok(()) => Ok(()),
        Err(first) => {
            const GITHUB: &str = "https://github.com/dengxibo/sumatrapdf-plus/";
            const GITEE: &str = "https://gitee.com/dengxibo/sumatrapdf-plus/";
            if let Some(rest) = url.strip_prefix(GITHUB) {
                let gitee_url = format!("{GITEE}{rest}");
                download_update_once(&gitee_url, &dest_path).map_err(|_| first)
            } else {
                Err(first)
            }
        }
    }
}

#[tauri::command]
fn delete_bookmark(doc_id: i32, page_no: i32) -> Result<(), ApiError> {
    let rc = unsafe { doc_delete_bookmark(doc_id, page_no) };
    if rc != CORE_OK && rc != 2 {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn get_saved_state(doc_id: i32) -> Result<PageState, ApiError> {
    let mut st: CorePageState = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_saved_state(doc_id, &mut st) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(PageState {
        page_no: st.page_no,
        zoom: c_array_to_string(&st.zoom),
        rotation: st.rotation,
        scroll_x: st.scroll_x,
        scroll_y: st.scroll_y,
    })
}

#[tauri::command]
fn save_doc_state(
    doc_id: i32,
    page_no: i32,
    zoom: String,
    rotation: i32,
    scroll_x: f32,
    scroll_y: f32,
) -> Result<(), ApiError> {
    let mut st: CorePageState = unsafe { std::mem::zeroed() };
    st.page_no = page_no;
    copy_zoom(&mut st.zoom, &zoom);
    st.rotation = rotation;
    st.scroll_x = scroll_x;
    st.scroll_y = scroll_y;
    let rc = unsafe { doc_save_state(doc_id, &st) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let rc = unsafe { settings_save() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn recent_files_get() -> Result<Vec<RecentFile>, ApiError> {
    let mut rf: CoreRecentFiles = unsafe { std::mem::zeroed() };
    let rc = unsafe { c_recent_files_get(&mut rf) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut items = Vec::new();
    if !rf.items.is_null() && rf.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(rf.items, rf.count as usize) };
        for f in slice {
            items.push(RecentFile {
                path: c_ptr_to_string(f.path),
                page_no: f.page_no,
                zoom: c_array_to_string(&f.zoom),
                rotation: f.rotation,
                open_count: f.open_count,
                is_pinned: f.is_pinned != 0,
                favorite_count: f.favorite_count,
            });
        }
    }
    unsafe { core_free_recent_files(&mut rf) };
    Ok(items)
}

#[tauri::command]
fn recent_files_remove(path: String) -> Result<(), ApiError> {
    let cpath = make_cstring(&path)?;
    let rc = unsafe { c_recent_files_remove(cpath.as_ptr()) };
    if rc != CORE_OK && rc != 2 {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn recent_files_clear() -> Result<(), ApiError> {
    let rc = unsafe { c_recent_files_clear() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn session_get() -> Result<SessionInfo, ApiError> {
    let mut sess: CoreSession = unsafe { std::mem::zeroed() };
    let rc = unsafe { c_session_get(&mut sess) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let mut tabs = Vec::new();
    if !sess.tabs.is_null() && sess.count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(sess.tabs, sess.count as usize) };
        for t in slice {
            tabs.push(SessionTab {
                path: c_ptr_to_string(t.path),
                page_no: t.page_no,
                zoom: c_array_to_string(&t.zoom),
                rotation: t.rotation,
            });
        }
    }
    let active_index = sess.active_index;
    unsafe { core_free_session(&mut sess) };
    Ok(SessionInfo { tabs, active_index })
}

#[tauri::command]
fn save_session(tabs: Vec<SessionTab>, active_index: i32) -> Result<(), ApiError> {
    let cstrings: Vec<CString> = tabs
        .iter()
        .map(|t| make_cstring(&t.path))
        .collect::<Result<_, _>>()?;
    let mut raw: Vec<CoreSessionTab> = Vec::with_capacity(tabs.len());
    for (i, t) in tabs.iter().enumerate() {
        let mut entry: CoreSessionTab = unsafe { std::mem::zeroed() };
        entry.path = cstrings[i].as_ptr() as *mut c_char;
        entry.page_no = t.page_no;
        copy_zoom(&mut entry.zoom, &t.zoom);
        entry.rotation = t.rotation;
        raw.push(entry);
    }
    let rc = unsafe { session_set(raw.as_ptr(), raw.len() as i32, active_index) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let rc = unsafe { settings_save() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn settings_save_cmd() -> Result<(), ApiError> {
    let rc = unsafe { settings_save() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn settings_get_string_cmd(name: String) -> Result<String, ApiError> {
    let cname = make_cstring(&name)?;
    let ptr = unsafe { settings_get_string(cname.as_ptr()) };
    if ptr.is_null() {
        return Err(ApiError::from_rc(2));
    }
    let value = c_ptr_to_string(ptr);
    unsafe { core_free(ptr as *mut c_void) };
    Ok(value)
}

#[tauri::command]
fn settings_set_string_cmd(name: String, value: String) -> Result<(), ApiError> {
    let cname = make_cstring(&name)?;
    let cvalue = make_cstring(&value)?;
    let rc = unsafe { settings_set_string(cname.as_ptr(), cvalue.as_ptr()) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn settings_set_bool_cmd(name: String, value: bool) -> Result<(), ApiError> {
    let cname = make_cstring(&name)?;
    let rc = unsafe { settings_set_bool(cname.as_ptr(), if value { 1 } else { 0 }) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn settings_set_int_cmd(name: String, value: i32) -> Result<(), ApiError> {
    let cname = make_cstring(&name)?;
    let rc = unsafe { settings_set_int(cname.as_ptr(), value) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn persist_window_bounds(window: tauri::Window) -> Result<(), ApiError> {
    let pos = window.outer_position().map_err(|e| ApiError {
        code: 7,
        message: e.to_string(),
    })?;
    let size = window.outer_size().map_err(|e| ApiError {
        code: 7,
        message: e.to_string(),
    })?;
    let scale = window.scale_factor().unwrap_or(1.0);
    let pos = pos.to_logical::<f64>(scale);
    let size = size.to_logical::<f64>(scale);
    let name = CString::new("WindowPos").unwrap();
    let rc = unsafe {
        settings_set_rect(
            name.as_ptr(),
            pos.x as f32,
            pos.y as f32,
            size.width as f32,
            size.height as f32,
        )
    };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    let rc = unsafe { settings_save() };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn settings_get_bool_cmd(name: String) -> Result<bool, ApiError> {
    let cname = make_cstring(&name)?;
    let mut v = 0i32;
    let rc = unsafe { settings_get_bool(cname.as_ptr(), &mut v) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(v != 0)
}

#[tauri::command]
fn settings_get_int_cmd(name: String) -> Result<i32, ApiError> {
    let cname = make_cstring(&name)?;
    let mut v = 0i32;
    let rc = unsafe { settings_get_int(cname.as_ptr(), &mut v) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(v)
}

#[tauri::command]
fn settings_get_rect_cmd(name: String) -> Result<CoreRect, ApiError> {
    let cname = make_cstring(&name)?;
    let mut r = CoreRect::default();
    let rc = unsafe { settings_get_rect(cname.as_ptr(), &mut r) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(r)
}

#[tauri::command]
fn settings_set_rect_cmd(
    name: String,
    x: f32,
    y: f32,
    width: f32,
    height: f32,
) -> Result<(), ApiError> {
    let cname = make_cstring(&name)?;
    let rc = unsafe { settings_set_rect(cname.as_ptr(), x, y, width, height) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(())
}

#[tauri::command]
fn resolve_font(name: String) -> Result<String, ApiError> {
    let cname = make_cstring(&name)?;
    let ptr = unsafe { settings_resolve_font(cname.as_ptr()) };
    if ptr.is_null() {
        return Err(ApiError::from_rc(7));
    }
    let out = c_ptr_to_string(ptr);
    unsafe { core_free(ptr as *mut c_void) };
    Ok(out)
}

fn read_theme_info() -> ThemeInfo {
    let mut info: CoreThemeInfo = unsafe { std::mem::zeroed() };
    let rc = unsafe { theme_get_info(&mut info) };
    if rc != CORE_OK {
        return ThemeInfo {
            name: "Light-Warm".to_string(),
            is_dark: false,
            background: 0xebe6da,
            surface: 0xf5f1e8,
            border: 0xd8d2c4,
            text: 0x333333,
            secondary_text: 0x6b6255,
            accent: 0x0020a0,
            page_background: 0xf7f3e8,
            page_text: 0x333333,
        };
    }
    ThemeInfo {
        name: c_array_to_string(&info.name),
        is_dark: info.is_dark != 0,
        background: info.background,
        surface: info.surface,
        border: info.border,
        text: info.text,
        secondary_text: info.secondary_text,
        accent: info.accent,
        page_background: info.page_background,
        page_text: info.page_text,
    }
}

#[tauri::command]
fn theme_get() -> ThemeInfo {
    read_theme_info()
}

#[tauri::command]
fn theme_set_cmd(name: String) -> Result<ThemeInfo, ApiError> {
    let cname = make_cstring(&name)?;
    let rc = unsafe { theme_set(cname.as_ptr()) };
    if rc != CORE_OK {
        return Err(ApiError::from_rc(rc));
    }
    Ok(read_theme_info())
}

#[tauri::command]
fn set_window_title(window: tauri::Window, title: String) -> Result<(), String> {
    window.set_title(&title).map_err(|e| e.to_string())
}

#[tauri::command]
fn quit_app(app: tauri::AppHandle) {
    app.exit(0);
}

#[cfg(target_os = "macos")]
fn set_app_icon() {
    use objc2::{AllocAnyThread, MainThreadMarker};
    use objc2_app_kit::{NSApplication, NSImage};
    use objc2_foundation::NSData;

    let Some(mtm) = MainThreadMarker::new() else {
        return;
    };
    let data = NSData::with_bytes(include_bytes!("../icons/icon.icns"));
    let Some(image) = NSImage::initWithData(NSImage::alloc(), &data) else {
        return;
    };
    let app = NSApplication::sharedApplication(mtm);
    unsafe { app.setApplicationIconImage(Some(&image)) };
}

fn push_and_emit(app: &tauri::AppHandle, files: Vec<String>) {
    if files.is_empty() {
        return;
    }
    app.state::<AppState>().push_files(files.clone());
    let _ = app.emit("open-files", files);
}

fn main() {
    let builder = tauri::Builder::default()
        .manage(AppState::default())
        .setup(|app| {
            unsafe {
                core_init();
                settings_load();
            }
            #[cfg(target_os = "macos")]
            set_app_icon();
            let handle = app.handle().clone();
            let ctx = Box::into_raw(Box::new(handle.clone()));
            unsafe {
                core_set_event_callback(Some(core_event_callback), ctx as *mut c_void);
            }
            build_menu(&handle)?;
            let files: Vec<String> = std::env::args()
                .skip(1)
                .filter(|a| !a.starts_with('-') && std::path::Path::new(a).is_file())
                .collect();
            if !files.is_empty() {
                app.state::<AppState>().push_files(files);
            }
            Ok(())
        })
        .on_menu_event(|app, event| {
            let id = event.id().0.clone();
            let _ = app.emit("menu-command", id);
        })
        .on_window_event(|window, event| {
            if let WindowEvent::DragDrop(tauri::DragDropEvent::Drop { paths, .. }) = event {
                let files: Vec<String> = paths
                    .iter()
                    .map(|p| p.to_string_lossy().into_owned())
                    .collect();
                let app = window.app_handle().clone();
                push_and_emit(&app, files);
            }
        })
        .invoke_handler(tauri::generate_handler![
            pick_files,
            take_pending_files,
            open_document,
            close_document,
            is_loading,
            get_page_count,
            get_page_size,
            render_page_tile,
            render_thumbnail,
            cancel_render,
            get_toc,
            get_text_geometry,
            get_page_label,
            search_all,
            get_bookmarks,
            add_bookmark,
            delete_bookmark,
            get_annotations,
            add_annotation,
            update_annotation,
            delete_annotation,
            has_unsaved_annotations,
            save_annotations,
            tts_start,
            tts_pause,
            tts_resume,
            tts_stop,
            tts_get_state,
            tts_voices,
            get_media_overlays,
            media_overlay_play,
            media_overlay_pause,
            media_overlay_resume,
            media_overlay_stop,
            media_overlay_state,
            http_fetch,
            ai_chat,
            ai_test_connection,
            ai_translate,
            ai_generate_toc,
            word_lookup,
            current_app_version,
            check_for_update,
            save_page_image,
            get_crash_logs,
            read_crash_log,
            get_ocr_status,
            download_ocr_models,
            ocr_page,
            default_download_path,
            download_update,
            get_saved_state,
            save_doc_state,
            recent_files_get,
            recent_files_remove,
            recent_files_clear,
            session_get,
            save_session,
            settings_save_cmd,
            settings_get_string_cmd,
            settings_set_string_cmd,
            settings_get_bool_cmd,
            settings_set_bool_cmd,
            settings_get_int_cmd,
            settings_set_int_cmd,
            persist_window_bounds,
            settings_get_rect_cmd,
            settings_set_rect_cmd,
            resolve_font,
            theme_get,
            theme_set_cmd,
            set_window_title,
            quit_app
        ]);

    let app = builder
        .build(tauri::generate_context!())
        .expect("error while building tauri application");
    app.run(|app_handle, event| {
        if let tauri::RunEvent::Opened { urls } = event {
            let files: Vec<String> = urls
                .into_iter()
                .filter_map(|u| u.to_file_path().ok())
                .map(|p| p.to_string_lossy().into_owned())
                .collect();
            push_and_emit(app_handle, files);
        }
    });
}

#[cfg(test)]
mod tool_tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    fn mock_http(status: u16, body: &str) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").expect("bind mock server");
        let addr = listener.local_addr().expect("mock addr");
        let body = body.to_string();
        std::thread::spawn(move || {
            if let Ok((mut stream, _)) = listener.accept() {
                let mut buf = [0u8; 8192];
                let n = stream.read(&mut buf).unwrap_or(0);
                let request = String::from_utf8_lossy(&buf[..n]).to_string();
                let mut content_len = 0usize;
                for line in request.lines() {
                    if let Some(value) = line.strip_prefix("Content-Length: ") {
                        content_len = value.trim().parse().unwrap_or(0);
                    } else if let Some(value) = line.strip_prefix("content-length: ") {
                        content_len = value.trim().parse().unwrap_or(0);
                    }
                }
                let header_end = request.find("\r\n\r\n").map(|i| i + 4).unwrap_or(n);
                let mut body_have = n.saturating_sub(header_end);
                while body_have < content_len {
                    let got = stream.read(&mut buf).unwrap_or(0);
                    if got == 0 {
                        break;
                    }
                    body_have += got;
                }
                let reason = if status == 200 { "OK" } else { "ERR" };
                let response = format!(
                    "HTTP/1.1 {status} {reason}\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                    body.len()
                );
                let _ = stream.write_all(response.as_bytes());
                let _ = stream.flush();
            }
        });
        format!("http://{addr}")
    }

    #[test]
    fn ai_chat_parses_openai_response() {
        let url = mock_http(200, r#"{"choices":[{"message":{"content":"你好世界"}}]}"#);
        let reply = ai_chat_impl(&url, "key", "model", Some("sys"), "hi", 5000).expect("ai reply");
        assert_eq!(reply, "你好世界");
    }

    #[test]
    fn ai_chat_reports_http_error() {
        let url = mock_http(401, r#"{"error":{"message":"bad key"}}"#);
        let err = ai_chat_impl(&url, "", "model", None, "hi", 5000).expect_err("ai error");
        assert!(err.message.contains("bad key"), "{}", err.message);
    }

    #[test]
    fn word_lookup_parses_youdao_entries() {
        let url = mock_http(
            200,
            r#"{"data":{"entries":[{"entry":"hello","explain":"int. 喂；哈罗"}]}}"#,
        );
        let result =
            word_lookup("hello".into(), Some(format!("{url}/suggest"))).expect("word lookup");
        assert_eq!(result.word, "hello");
        assert_eq!(result.translation, "int. 喂；哈罗");
        assert_eq!(result.entries.len(), 1);
    }
}
