use serde::Serialize;
use std::ffi::{CStr, CString};
use std::os::raw::c_char;
use std::sync::Mutex;
use tauri::ipc::Response;
use tauri::State;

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

extern "C" {
    fn core_init() -> i32;
    fn core_last_error() -> *const c_char;
    fn doc_open(path: *const c_char, out_doc_id: *mut i32) -> i32;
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
    fn core_free_tile(tile: *mut CoreTile);
    fn settings_load() -> i32;
}

#[derive(Serialize)]
struct DocInfo {
    id: i32,
    page_count: i32,
    title: String,
    author: String,
    file_path: String,
}

#[derive(Serialize)]
struct PageSize {
    width: f32,
    height: f32,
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

#[tauri::command]
fn open_document(path: String, state: State<'_, Mutex<Option<i32>>>) -> Result<DocInfo, String> {
    let cpath = CString::new(path).map_err(|_| "path contains NUL".to_string())?;
    let mut doc_id = 0i32;
    let rc = unsafe { doc_open(cpath.as_ptr(), &mut doc_id) };
    if rc != 0 {
        return Err(err_text());
    }
    let mut meta: CoreDocMeta = unsafe { std::mem::zeroed() };
    let rc = unsafe { doc_get_meta(doc_id, &mut meta) };
    if rc != 0 {
        unsafe { doc_close(doc_id) };
        return Err(err_text());
    }
    let mut guard = state.lock().map_err(|_| "state poisoned".to_string())?;
    if let Some(old) = guard.replace(doc_id) {
        unsafe { doc_close(old) };
    }
    Ok(DocInfo {
        id: doc_id,
        page_count: meta.page_count,
        title: c_array_to_string(&meta.title),
        author: c_array_to_string(&meta.author),
        file_path: c_array_to_string(&meta.file_path),
    })
}

#[tauri::command]
fn close_document(state: State<'_, Mutex<Option<i32>>>) {
    if let Ok(mut guard) = state.lock() {
        if let Some(id) = guard.take() {
            unsafe { doc_close(id) };
        }
    }
}

#[tauri::command]
fn get_page_count(doc_id: i32) -> Result<i32, String> {
    let mut count = 0i32;
    let rc = unsafe { doc_get_page_count(doc_id, &mut count) };
    if rc != 0 {
        return Err(err_text());
    }
    Ok(count)
}

#[tauri::command]
fn is_loading(doc_id: i32) -> bool {
    unsafe { doc_is_loading(doc_id) > 0 }
}

#[tauri::command]
fn get_page_size(doc_id: i32, page_no: i32) -> Result<PageSize, String> {
    let mut size = CorePageSize {
        width: 0.0,
        height: 0.0,
    };
    let rc = unsafe { doc_get_page_size(doc_id, page_no, &mut size) };
    if rc != 0 {
        return Err(err_text());
    }
    Ok(PageSize {
        width: size.width,
        height: size.height,
    })
}

#[tauri::command]
fn render_page_tile(doc_id: i32, page_no: i32, zoom: f32) -> Result<Response, String> {
    let mut tile: CoreTile = unsafe { std::mem::zeroed() };
    let rc = unsafe { render_tile(doc_id, page_no, zoom, 0, 0, 0, 0, 0, &mut tile) };
    if rc != 0 {
        return Err(err_text());
    }
    let len = (tile.stride * tile.height).max(0) as usize;
    let mut out = Vec::with_capacity(len + 16);
    out.extend_from_slice(b"TILE");
    out.extend_from_slice(&tile.width.to_le_bytes());
    out.extend_from_slice(&tile.height.to_le_bytes());
    out.extend_from_slice(&tile.stride.to_le_bytes());
    if !tile.pixels.is_null() && len > 0 {
        let pixels = unsafe { std::slice::from_raw_parts(tile.pixels, len) };
        out.extend_from_slice(pixels);
    }
    unsafe { core_free_tile(&mut tile) };
    Ok(Response::new(out))
}

fn main() {
    tauri::Builder::default()
        .manage(Mutex::new(None::<i32>))
        .setup(|_| {
            unsafe {
                core_init();
                settings_load();
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            open_document,
            close_document,
            get_page_count,
            is_loading,
            get_page_size,
            render_page_tile
        ])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
