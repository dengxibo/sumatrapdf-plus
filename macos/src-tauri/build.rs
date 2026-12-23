use std::path::PathBuf;

fn main() {
    tauri_build::build();
    let manifest = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let profile = std::env::var("PROFILE").unwrap_or_else(|_| "debug".to_string());
    let out_sub = if profile == "release" {
        "macos-rel64"
    } else {
        "macos-dbg64"
    };
    let lib_dir = manifest.join("../../out").join(out_sub).join("lib");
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
    println!("cargo:rerun-if-changed={}", lib_dir.display());
    println!("cargo:rerun-if-changed=../web");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        let plist = manifest.join("Info.plist");
        println!(
            "cargo:rustc-link-arg=-Wl,-sectcreate,__TEXT,__info_plist,{}",
            plist.display()
        );
        println!("cargo:rerun-if-changed={}", plist.display());
    }
}
