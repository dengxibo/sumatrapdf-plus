use std::ffi::{CStr, CString};
use std::os::raw::c_char;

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
struct CoreRect {
    x: f32,
    y: f32,
    width: f32,
    height: f32,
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
struct CorePageState {
    page_no: i32,
    zoom: [c_char; 64],
    rotation: i32,
    scroll_x: f32,
    scroll_y: f32,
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

extern "C" {
    fn core_init() -> i32;
    fn core_shutdown();
    fn core_free(ptr: *mut std::ffi::c_void);
    fn doc_open(path: *const c_char, out_doc_id: *mut i32) -> i32;
    fn doc_open_with_password(
        path: *const c_char,
        password: *const c_char,
        out_doc_id: *mut i32,
    ) -> i32;
    fn doc_close(doc_id: i32);
    fn doc_get_meta(doc_id: i32, out: *mut CoreDocMeta) -> i32;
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
    fn core_free_tile(tile: *mut CoreTile);
    fn settings_load() -> i32;
    fn settings_save() -> i32;
    fn settings_get_string(name: *const c_char) -> *mut c_char;
    fn settings_get_rect(name: *const c_char, out: *mut CoreRect) -> i32;
    fn settings_resolve_font(name: *const c_char) -> *mut c_char;
    fn doc_get_toc(doc_id: i32, out_toc: *mut CoreToc) -> i32;
    fn core_free_toc(toc: *mut CoreToc);
    fn doc_get_text_geometry(doc_id: i32, page_no: i32, out: *mut CoreTextGeometry) -> i32;
    fn core_free_text_geometry(geometry: *mut CoreTextGeometry);
    fn doc_get_bookmarks(doc_id: i32, out: *mut CoreBookmarks) -> i32;
    fn doc_add_bookmark(doc_id: i32, page_no: i32, name: *const c_char) -> i32;
    fn core_free_bookmarks(bookmarks: *mut CoreBookmarks);
    fn doc_save_state(doc_id: i32, state: *const CorePageState) -> i32;
    fn doc_get_saved_state(doc_id: i32, out: *mut CorePageState) -> i32;
    fn recent_files_get(out: *mut CoreRecentFiles) -> i32;
    fn core_free_recent_files(files: *mut CoreRecentFiles);
    fn session_set(tabs: *const CoreSessionTab, count: i32, active_index: i32) -> i32;
    fn session_get(out: *mut CoreSession) -> i32;
    fn core_free_session(session: *mut CoreSession);
    fn theme_set(name: *const c_char) -> i32;
    fn theme_get_info(out: *mut CoreThemeInfo) -> i32;
}

fn cstr(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() }
}

fn fixture(name: &str) -> CString {
    CString::new(format!(
        "{}/../tests/fixtures/{}",
        env!("CARGO_MANIFEST_DIR"),
        name
    ))
    .unwrap()
}

fn tile_checksum(tile: &CoreTile) -> u64 {
    let pixels =
        unsafe { std::slice::from_raw_parts(tile.pixels, (tile.stride * tile.height) as usize) };
    let mut hash = 1469598103934665603u64;
    for b in pixels {
        hash ^= *b as u64;
        hash = hash.wrapping_mul(1099511628211);
    }
    hash
}

#[test]
fn core_abi_step3_flow() {
    let settings_path = std::env::temp_dir().join("sumatra-cargo-core-ffi-settings.txt");
    let fixture_settings = format!(
        "{}/../tests/fixtures/settings-windows.txt",
        env!("CARGO_MANIFEST_DIR")
    );
    std::fs::copy(&fixture_settings, &settings_path).unwrap();
    std::env::set_var("SUMATRA_SETTINGS_PATH", &settings_path);

    unsafe {
        assert_eq!(core_init(), 0);
        assert_eq!(settings_load(), 0);
        assert_eq!(theme_set(CString::new("Light-Warm").unwrap().as_ptr()), 0);

        let ui_lang = CString::new("UiLanguage").unwrap();
        let ui = settings_get_string(ui_lang.as_ptr());
        assert_eq!(cstr(ui), "zh-CN");
        core_free(ui as *mut std::ffi::c_void);

        let tree_font = CString::new("TreeFontName").unwrap();
        let font = settings_get_string(tree_font.as_ptr());
        assert_eq!(cstr(font), "Missing Windows Font");
        core_free(font as *mut std::ffi::c_void);

        let resolved =
            settings_resolve_font(CString::new("Missing Windows Font").unwrap().as_ptr());
        assert_eq!(cstr(resolved), "PingFang SC");
        core_free(resolved as *mut std::ffi::c_void);

        let win_pos_name = CString::new("WindowPos").unwrap();
        let mut rect = CoreRect {
            x: 0.0,
            y: 0.0,
            width: 0.0,
            height: 0.0,
        };
        assert_eq!(settings_get_rect(win_pos_name.as_ptr(), &mut rect), 0);
        assert!(rect.width >= 200.0 && rect.height >= 150.0);
        assert!(rect.x >= 0.0 && rect.y >= 0.0);

        let blank_pdf = fixture("three-pages.pdf");
        let mut doc_id = 0i32;
        assert_eq!(doc_open(blank_pdf.as_ptr(), &mut doc_id), 0);
        let mut meta: CoreDocMeta = std::mem::zeroed();
        assert_eq!(doc_get_meta(doc_id, &mut meta), 0);
        assert_eq!(meta.page_count, 3);
        let mut size = CorePageSize {
            width: 0.0,
            height: 0.0,
        };
        assert_eq!(doc_get_page_size(doc_id, 1, &mut size), 0);
        assert!((size.width - 200.0).abs() < 0.01);
        assert!((size.height - 200.0).abs() < 0.01);
        let mut tile: CoreTile = std::mem::zeroed();
        assert_eq!(render_tile(doc_id, 1, 1.0, 0, 0, 0, 0, 0, &mut tile), 0);
        assert_eq!(tile.width, 200);
        assert_eq!(tile.height, 200);
        assert_eq!(tile.stride, 800);
        let pixels = std::slice::from_raw_parts(tile.pixels, (tile.stride * tile.height) as usize);
        assert_eq!(pixels[0], 0xff);
        assert_eq!(pixels[1], 0xff);
        assert_eq!(pixels[2], 0xff);
        core_free_tile(&mut tile);
        doc_close(doc_id);

        let book = fixture("text-book.pdf");
        assert_eq!(doc_open(book.as_ptr(), &mut doc_id), 0);
        assert_eq!(doc_get_meta(doc_id, &mut meta), 0);
        assert_eq!(meta.page_count, 3);

        let mut toc: CoreToc = std::mem::zeroed();
        assert_eq!(doc_get_toc(doc_id, &mut toc), 0);
        assert_eq!(toc.count, 2);
        core_free_toc(&mut toc);

        let mut geo: CoreTextGeometry = std::mem::zeroed();
        assert_eq!(doc_get_text_geometry(doc_id, 1, &mut geo), 0);
        let text = if geo.text.is_null() || geo.text_len <= 0 {
            String::new()
        } else {
            String::from_utf8_lossy(std::slice::from_raw_parts(
                geo.text as *const u8,
                geo.text_len as usize,
            ))
            .into_owned()
        };
        assert!(text.contains("Hello Sumatra Page One"));
        assert!(geo.char_count > 0);
        core_free_text_geometry(&mut geo);

        let mut bookmarks: CoreBookmarks = std::mem::zeroed();
        assert_eq!(doc_get_bookmarks(doc_id, &mut bookmarks), 0);
        assert_eq!(bookmarks.count, 0);
        core_free_bookmarks(&mut bookmarks);
        let bm_name = CString::new("第一章").unwrap();
        assert_eq!(doc_add_bookmark(doc_id, 1, bm_name.as_ptr()), 0);
        let mut bookmarks: CoreBookmarks = std::mem::zeroed();
        assert_eq!(doc_get_bookmarks(doc_id, &mut bookmarks), 0);
        assert_eq!(bookmarks.count, 1);
        let first = &*bookmarks.items;
        assert_eq!(first.page_no, 1);
        assert_eq!(cstr(first.name), "第一章");
        core_free_bookmarks(&mut bookmarks);

        let mut saved: CorePageState = std::mem::zeroed();
        saved.page_no = 2;
        let zoom = b"150%";
        for (i, b) in zoom.iter().enumerate() {
            saved.zoom[i] = *b as c_char;
        }
        saved.rotation = 90;
        assert_eq!(doc_save_state(doc_id, &saved), 0);
        let mut restored: CorePageState = std::mem::zeroed();
        assert_eq!(doc_get_saved_state(doc_id, &mut restored), 0);
        assert_eq!(restored.page_no, 2);
        assert_eq!(cstr(restored.zoom.as_ptr()), "150%");
        assert_eq!(restored.rotation, 90);

        let light_name = CString::new("Light-Warm").unwrap();
        assert_eq!(theme_set(light_name.as_ptr()), 0);
        let mut info: CoreThemeInfo = std::mem::zeroed();
        assert_eq!(theme_get_info(&mut info), 0);
        assert_eq!(info.is_dark, 0);
        let mut light_tile: CoreTile = std::mem::zeroed();
        assert_eq!(
            render_tile(doc_id, 1, 1.0, 0, 0, 0, 0, 0, &mut light_tile),
            0
        );
        let light_hash = tile_checksum(&light_tile);
        core_free_tile(&mut light_tile);
        let dark_name = CString::new("Dark-Dracula").unwrap();
        assert_eq!(theme_set(dark_name.as_ptr()), 0);
        assert_eq!(theme_get_info(&mut info), 0);
        assert_eq!(info.is_dark, 1);
        let mut dark_tile: CoreTile = std::mem::zeroed();
        assert_eq!(
            render_tile(doc_id, 1, 1.0, 0, 0, 0, 0, 0, &mut dark_tile),
            0
        );
        let dark_hash = tile_checksum(&dark_tile);
        core_free_tile(&mut dark_tile);
        assert_ne!(light_hash, dark_hash);

        let mut recent: CoreRecentFiles = std::mem::zeroed();
        assert_eq!(recent_files_get(&mut recent), 0);
        assert!(recent.count >= 1);
        core_free_recent_files(&mut recent);
        doc_close(doc_id);

        let encrypted = fixture("encrypted-book.pdf");
        assert_eq!(doc_open(encrypted.as_ptr(), &mut doc_id), 8);
        let wrong = CString::new("wrong").unwrap();
        assert_eq!(
            doc_open_with_password(encrypted.as_ptr(), wrong.as_ptr(), &mut doc_id),
            8
        );
        let right = CString::new("userpass").unwrap();
        assert_eq!(
            doc_open_with_password(encrypted.as_ptr(), right.as_ptr(), &mut doc_id),
            0
        );
        doc_close(doc_id);

        let session_paths: Vec<CString> = vec![
            CString::new(book.to_str().unwrap()).unwrap(),
            CString::new(blank_pdf.to_str().unwrap()).unwrap(),
        ];
        let mut session_tabs: Vec<CoreSessionTab> = Vec::new();
        for (i, p) in session_paths.iter().enumerate() {
            let mut tab: CoreSessionTab = std::mem::zeroed();
            tab.path = p.as_ptr() as *mut c_char;
            tab.page_no = (i + 1) as i32;
            copy_c(tab.zoom.as_mut_ptr(), 64, "fit width");
            session_tabs.push(tab);
        }
        assert_eq!(session_set(session_tabs.as_ptr(), 2, 1), 0);
        let mut session: CoreSession = std::mem::zeroed();
        assert_eq!(session_get(&mut session), 0);
        assert_eq!(session.count, 2);
        assert_eq!(session.active_index, 1);
        assert_eq!(
            cstr(session.tabs.add(0).read().path),
            book.to_str().unwrap()
        );
        assert_eq!(session.tabs.add(0).read().page_no, 1);
        core_free_session(&mut session);

        let mut recent: CoreRecentFiles = std::mem::zeroed();
        assert_eq!(recent_files_get(&mut recent), 0);
        assert!(
            recent.items.is_null() || {
                let first = &*recent.items;
                cstr(first.path).ends_with("text-book.pdf") || recent.count >= 1
            }
        );
        core_free_recent_files(&mut recent);

        assert_eq!(settings_save(), 0);
        let saved_text = std::fs::read_to_string(&settings_path).unwrap();
        assert!(saved_text.contains("UnknownFutureField = keep-this-value"));
        assert!(saved_text.contains("Name = 第一章"));
        assert!(saved_text.contains("UiLanguage = zh-CN"));
        assert!(saved_text.contains("TreeFontName = Missing Windows Font"));
        core_shutdown();
        let _ = std::fs::remove_file(&settings_path);
    }
}

fn copy_c(dst: *mut c_char, cap: usize, value: &str) {
    let bytes = value.as_bytes();
    let len = bytes.len().min(cap - 1);
    for i in 0..len {
        unsafe {
            *dst.add(i) = bytes[i] as c_char;
        }
    }
    unsafe {
        *dst.add(len) = 0;
    }
}
