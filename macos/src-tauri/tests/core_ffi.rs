use std::ffi::CString;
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

extern "C" {
    fn core_init() -> i32;
    fn core_shutdown();
    fn doc_open(path: *const c_char, out_doc_id: *mut i32) -> i32;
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
}

#[test]
fn renders_pdf_tile_through_core_abi() {
    unsafe {
        assert_eq!(core_init(), 0);
        let _ = settings_load();
        let path = CString::new(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../tests/fixtures/three-pages.pdf"
        ))
        .unwrap();
        let mut doc_id = 0i32;
        assert_eq!(doc_open(path.as_ptr(), &mut doc_id), 0);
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
        assert!(!tile.pixels.is_null());
        let pixels = std::slice::from_raw_parts(tile.pixels, (tile.stride * tile.height) as usize);
        assert_eq!(pixels[0], 0xff);
        assert_eq!(pixels[1], 0xff);
        assert_eq!(pixels[2], 0xff);
        core_free_tile(&mut tile);
        doc_close(doc_id);
        let _ = settings_save();
        core_shutdown();
    }
}
