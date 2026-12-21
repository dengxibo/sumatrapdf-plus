use std::path::PathBuf;

fn main() {
    tauri_build::build();
    let manifest = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let lib_dir = manifest.join("../../out/macos-dbg64/lib");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    for lib in [
        "sumatra-bridge",
        "sumatra-core-mac",
        "sumatra-mac-compat",
        "mupdf",
        "mupdf-libs",
        "libdjvu",
        "libarchive",
        "libchm",
        "mupdf-fonts",
        "zlib",
        "sumatra-core-mac",
        "sumatra-mac-compat",
    ] {
        println!("cargo:rustc-link-lib=static={lib}");
    }
    for framework in [
        "CoreFoundation",
        "CoreGraphics",
        "CoreText",
        "Foundation",
        "ImageIO",
        "CoreServices",
        "Security",
        "AppKit",
        "AVFoundation",
    ] {
        println!("cargo:rustc-link-lib=framework={framework}");
    }
    println!("cargo:rustc-link-lib=dylib=c++");
    println!("cargo:rustc-link-lib=dylib=iconv");
    println!("cargo:rerun-if-changed=../../out/macos-dbg64/lib");
}
