import { mkdirSync, existsSync, statSync, readFileSync, writeFileSync, rmSync } from "node:fs";
import { Glob } from "bun";
import { cpus } from "node:os";
import { dirname, join, basename, extname } from "node:path";

const CC = "clang";
const CXX = "clang++";
const AR = "ar";
const JOBS = Math.max(1, cpus().length);
const MACOS_MIN = "-mmacosx-version-min=15.0";
const ARCH_ARGS = ["-arch", "arm64"];

interface FileGroup {
  dir: string;
  patterns: string[];
}

interface LibDef {
  name: string;
  files: FileGroup[];
  defines: string[];
  includes: string[];
  alwaysOptimize: boolean;
  exceptions?: boolean;
  rtti?: boolean;
  useShortWchar?: boolean;
  extraCflags?: string[];
}

interface Unit {
  src: string;
  obj: string;
  args: string[];
}

async function resolveSources(groups: FileGroup[]): Promise<string[]> {
  const exts = new Set(["c", "cpp", "cc", "m", "mm"]);
  const result = new Set<string>();
  for (const { dir, patterns } of groups) {
    for (const pat of patterns) {
      const glob = new Glob(join(dir, pat));
      for await (const path of glob.scan(".")) {
        const ext = extname(path).slice(1).toLowerCase();
        if (exts.has(ext)) result.add(path);
      }
    }
  }
  return [...result].sort();
}

function objPath(outDir: string, lib: string, src: string): string {
  const flat = src.replace(/[\\/]/g, "__").replace(/\.[^.]+$/, ".o");
  return join(outDir, "obj", lib, flat);
}

async function run(args: string[], cwd?: string): Promise<{ ok: boolean; stderr: string }> {
  const proc = Bun.spawn(args, { stdout: "ignore", stderr: "pipe", cwd });
  const code = await proc.exited;
  const stderr = await new Response(proc.stderr).text();
  return { ok: code === 0, stderr };
}

function isUpToDate(src: string, obj: string): boolean {
  if (!existsSync(obj)) return false;
  try {
    return statSync(obj).mtimeMs > statSync(src).mtimeMs;
  } catch {
    return false;
  }
}

async function compileAll(units: Unit[], outDir: string, label: string): Promise<void> {
  let idx = 0;
  let failed = 0;
  let done = 0;
  const total = units.length;

  async function worker() {
    while (true) {
      const i = idx++;
      if (i >= total) break;
      const u = units[i];
      mkdirSync(dirname(u.obj), { recursive: true });
      if (!isUpToDate(u.src, u.obj)) {
        const res = await run(u.args);
        if (!res.ok) {
          console.error(`FAILED: ${u.src}`);
          console.error(res.stderr.trimEnd().slice(0, 3000));
          failed++;
        }
      }
      done++;
      if (done % 50 === 0 || done === total) process.stdout.write(`\r  [${label}] ${done}/${total}`);
    }
  }

  await Promise.all(Array.from({ length: Math.min(JOBS, Math.max(1, total)) }, () => worker()));
  if (total > 0) process.stdout.write("\n");
  if (failed > 0) throw new Error(`${failed} file(s) failed to compile in ${label}`);
}

async function archive(lib: string, outDir: string, objs: string[]): Promise<string> {
  const archivePath = join(outDir, "lib", `lib${lib}.a`);
  mkdirSync(dirname(archivePath), { recursive: true });
  if (existsSync(archivePath)) rmSync(archivePath);
  const batch = 200;
  for (let i = 0; i < objs.length; i += batch) {
    const chunk = objs.slice(i, i + batch);
    const res = await run([AR, "rcs", archivePath, ...chunk]);
    if (!res.ok) throw new Error(`ar failed: ${res.stderr}`);
  }
  return archivePath;
}

const COMMON_C_DEFINES = ["_CRT_SECURE_NO_WARNINGS", "_USE_MATH_DEFINES"];

const zlib: LibDef = {
  name: "zlib",
  alwaysOptimize: true,
  defines: ["HAVE_UNISTD_H=1"],
  includes: ["ext/zlib"],
  files: [
    {
      dir: "ext/zlib",
      patterns: [
        "adler32.c", "compress.c", "crc32.c", "deflate.c", "inffast.c", "inflate.c", "inftrees.c", "trees.c",
        "zutil.c", "gzlib.c", "gzread.c", "gzwrite.c", "gzclose.c",
      ],
    },
  ],
};

const mupdfLibs: LibDef = {
  name: "mupdf-libs",
  alwaysOptimize: true,
  exceptions: true,
  defines: [
    "HAVE_STRING_H=1", "JBIG_NO_MEMENTO", "USE_JPIP", "OPJ_STATIC", "OPJ_EXPORTS",
    "FT2_BUILD_LIBRARY", 'FT_CONFIG_MODULES_H="slimftmodules.h"', 'FT_CONFIG_OPTIONS_H="slimftoptions.h"',
    "FT_CONFIG_OPTION_USE_BROTLI", "HAVE_FALLBACK=1", "HAVE_OT", "HAVE_UCDN", "HAVE_FREETYPE",
    "hb_malloc_impl=fz_hb_malloc", "hb_calloc_impl=fz_hb_calloc", "hb_realloc_impl=fz_hb_realloc",
    "hb_free_impl=fz_hb_free", "CMARK_GFM_STATIC_DEFINE",
  ],
  includes: [
    "ext/libjpeg-turbo", "ext/libjpeg-turbo/simd", "ext/jbig2dec", "mupdf/scripts/freetype",
    "ext/freetype/include", "ext/lcms2/include", "ext/harfbuzz/src/hb-ucdn", "ext/mujs",
    "ext/gumbo-parser/include", "ext/extract/include",
    "ext/brotli/c/include", "ext/zlib", "ext/cmark-gfm/src", "ext/cmark-gfm/extensions",
    "ext/md4c/src", "mupdf/include", "mupdf/generated",
  ],
  files: [
    {
      dir: "ext/libjpeg-turbo",
      patterns: [
        "jcomapi.c", "jdapimin.c", "jdapistd.c", "jdatadst.c", "jdatasrc.c", "jdcoefct.c", "jdcolor.c",
        "jddctmgr.c", "jdhuff.c", "jdinput.c", "jdmainct.c", "jdmarker.c", "jdmaster.c", "jdmerge.c",
        "jdpostct.c", "jdsample.c", "jdtrans.c", "jerror.c", "jfdctflt.c", "jfdctint.c", "jidctflt.c",
        "jidctfst.c", "jidctint.c", "jquant1.c", "jquant2.c", "jutils.c", "jmemmgr.c", "jmemnobs.c",
        "jaricom.c", "jdarith.c", "jfdctfst.c", "jdphuff.c", "jidctred.c", "jcapimin.c", "jcapistd.c",
        "jcarith.c", "jccoefct.c", "jccolor.c", "jcdctmgr.c", "jchuff.c", "jcinit.c", "jcmainct.c",
        "jcmarker.c", "jcmaster.c", "jcparam.c", "jcprepct.c", "jcsample.c", "jcphuff.c", "jsimd_none.c",
      ],
    },
    {
      dir: "ext/jbig2dec",
      patterns: [
        "jbig2.c", "jbig2_arith.c", "jbig2_arith_iaid.c", "jbig2_arith_int.c", "jbig2_generic.c",
        "jbig2_huffman.c", "jbig2_hufftab.c", "jbig2_halftone.c", "jbig2_image.c", "jbig2_mmr.c",
        "jbig2_page.c", "jbig2_refinement.c", "jbig2_segment.c", "jbig2_symbol_dict.c", "jbig2_text.c",
      ],
    },
    {
      dir: "ext/openjpeg/src/lib/openjp2",
      patterns: [
        "bio.c", "cidx_manager.c", "cio.c", "dwt.c", "event.c", "function_list.c", "ht_dec.c", "image.c",
        "invert.c", "j2k.c", "jp2.c", "mct.c", "mqc.c", "openjpeg.c", "opj_clock.c", "phix_manager.c",
        "pi.c", "ppix_manager.c", "sparse_array.c", "t1.c", "t2.c", "tcd.c", "tgt.c", "thix_manager.c",
        "thread.c", "tpix_manager.c",
      ],
    },
    {
      dir: "ext/freetype/src/base",
      patterns: [
        "ftbase.c", "ftbbox.c", "ftbitmap.c", "ftdebug.c", "ftfstype.c", "ftgasp.c", "ftglyph.c", "ftinit.c",
        "ftstroke.c", "ftsynth.c", "ftsystem.c", "fttype1.c", "ftotval.c",
      ],
    },
    {
      dir: "ext/freetype/src",
      patterns: [
        "cff/cff.c", "gzip/ftgzip.c", "psaux/psaux.c", "pshinter/pshinter.c", "psnames/psnames.c", "raster/raster.c",
        "sfnt/sfnt.c", "smooth/smooth.c", "truetype/truetype.c", "type1/type1.c", "cid/type1cid.c",
      ],
    },
    { dir: "ext/lcms2/src", patterns: ["*.c"] },
    {
      dir: "ext/harfbuzz/src",
      patterns: [
        "hb-aat-layout.cc", "hb-aat-map.cc", "hb-blob.cc", "hb-buffer.cc", "hb-buffer-verify.cc",
        "hb-buffer-serialize.cc", "hb-common.cc", "hb-face.cc", "hb-fallback-shape.cc", "hb-font.cc",
        "hb-ft.cc", "hb-map.cc", "hb-number.cc", "hb-ot-cff1-table.cc", "hb-ot-cff2-table.cc",
        "hb-ot-color.cc", "hb-ot-face.cc", "hb-ot-font.cc", "hb-ot-layout.cc", "hb-ot-map.cc",
        "hb-ot-math.cc", "hb-ot-meta.cc", "hb-ot-metrics.cc", "hb-ot-name.cc", "hb-ot-shape.cc",
        "hb-ot-shaper-arabic.cc", "hb-ot-shaper-default.cc", "hb-ot-shaper-hangul.cc",
        "hb-ot-shaper-hebrew.cc", "hb-ot-shaper-indic-table.cc", "hb-ot-shaper-indic.cc",
        "hb-ot-shaper-khmer.cc", "hb-ot-shaper-myanmar.cc", "hb-ot-shaper-syllabic.cc",
        "hb-ot-shaper-thai.cc", "hb-ot-shaper-use.cc", "hb-ot-shaper-vowel-constraints.cc",
        "hb-ot-shape-fallback.cc", "hb-ot-shape-normalize.cc", "hb-ot-tag.cc", "hb-ot-var.cc",
        "hb-set.cc", "hb-shape.cc", "hb-shape-plan.cc", "hb-shaper.cc", "hb-static.cc", "hb-unicode.cc",
        "hb-subset-cff-common.cc", "hb-subset-cff1.cc", "hb-subset-cff2.cc", "hb-subset-input.cc",
        "hb-subset-plan.cc", "hb-subset.cc", "hb-ucd.cc",
      ],
    },
    { dir: "ext/mujs", patterns: ["one.c"] },
    { dir: "ext/gumbo-parser/src", patterns: ["*.c"] },
    {
      dir: "ext/extract/src",
      patterns: [
        "alloc.c", "astring.c", "boxer.c", "buffer.c", "document.c", "docx.c", "docx_template.c", "extract.c",
        "html.c", "join.c", "json.c", "mem.c", "memento.c", "odt_template.c", "odt.c", "outf.c", "rect.c",
        "sys.c", "text.c", "xml.c", "zip.c",
      ],
    },
    {
      dir: "ext/cmark-gfm/src",
      patterns: [
        "arena.c", "blocks.c", "buffer.c", "cmark.c", "cmark_ctype.c", "footnotes.c", "houdini_href_e.c",
        "houdini_html_e.c", "houdini_html_u.c", "html.c", "inlines.c", "iterator.c", "linked_list.c", "map.c",
        "node.c", "plugin.c", "references.c", "registry.c", "scanners.c", "syntax_extension.c", "utf8.c",
      ],
    },
    {
      dir: "ext/cmark-gfm/extensions",
      patterns: [
        "autolink.c", "core-extensions.c", "ext_scanners.c", "strikethrough.c", "table.c", "tagfilter.c",
        "tasklist.c", "autoheaderid.c",
      ],
    },
    { dir: "ext/brotli/c/common", patterns: ["*.c"] },
    { dir: "ext/brotli/c/dec", patterns: ["*.c"] },
    { dir: "ext/brotli/c/enc", patterns: ["*.c"] },
    { dir: "ext/md4c/src", patterns: ["md4c.c", "md4c-html.c", "entity.c"] },
    { dir: "mupdf/source/tools", patterns: ["pdfinfo.c"] },
  ],
};

const libarchive: LibDef = {
  name: "libarchive",
  alwaysOptimize: true,
  defines: ['PLATFORM_CONFIG_H="libarchive_config_mac.h"', "HAVE_CONFIG_H"],
  includes: ["ext/libarchive/libarchive", "ext/libarchive", "ext/zlib", "macos/compat"],
  files: [
    {
      dir: "ext/libarchive/libarchive",
      patterns: [
        "archive_acl.c", "archive_check_magic.c", "archive_cmdline.c", "archive_cryptor.c", "archive_digest.c",
        "archive_entry.c", "archive_entry_copy_stat.c", "archive_entry_link_resolver.c", "archive_entry_sparse.c",
        "archive_entry_stat.c", "archive_entry_strmode.c", "archive_entry_xattr.c", "archive_hmac.c",
        "archive_match.c", "archive_options.c", "archive_pack_dev.c", "archive_pathmatch.c", "archive_ppmd7.c",
        "archive_ppmd8.c", "archive_random.c", "archive_rb.c", "archive_string.c", "archive_string_sprintf.c",
        "archive_time.c", "archive_util.c", "archive_version_details.c", "archive_virtual.c",
        "archive_blake2s_ref.c", "archive_blake2sp_ref.c", "archive_read.c", "archive_read_add_passphrase.c",
        "archive_read_append_filter.c", "archive_read_data_into_fd.c", "archive_read_extract.c",
        "archive_read_extract2.c", "archive_read_open_fd.c", "archive_read_open_file.c",
        "archive_read_open_filename.c", "archive_read_open_memory.c", "archive_read_set_format.c",
        "archive_read_set_options.c", "archive_read_support_filter_all.c", "archive_read_support_filter_by_code.c",
        "archive_read_support_filter_bzip2.c", "archive_read_support_filter_compress.c",
        "archive_read_support_filter_grzip.c", "archive_read_support_filter_gzip.c",
        "archive_read_support_filter_lrzip.c", "archive_read_support_filter_lz4.c",
        "archive_read_support_filter_lzop.c", "archive_read_support_filter_none.c",
        "archive_read_support_filter_program.c", "archive_read_support_filter_rpm.c",
        "archive_read_support_filter_uu.c", "archive_read_support_filter_xz.c",
        "archive_read_support_filter_zstd.c", "archive_read_support_format_7zip.c",
        "archive_read_support_format_all.c", "archive_read_support_format_ar.c",
        "archive_read_support_format_by_code.c", "archive_read_support_format_cab.c",
        "archive_read_support_format_cpio.c", "archive_read_support_format_empty.c",
        "archive_read_support_format_iso9660.c", "archive_read_support_format_lha.c",
        "archive_read_support_format_mtree.c", "archive_read_support_format_rar.c",
        "archive_read_support_format_rar5.c", "archive_read_support_format_raw.c",
        "archive_read_support_format_tar.c", "archive_read_support_format_warc.c",
        "archive_read_support_format_xar.c", "archive_read_support_format_zip.c", "xxhash.c",
        "archive_read_disk_posix.c", "archive_read_disk_set_standard_lookup.c", "archive_parse_date.c",
        "filter_fork_posix.c",
      ],
    },
  ],
};

const libchm: LibDef = {
  name: "libchm",
  alwaysOptimize: true,
  defines: ["_stricmp=strcasecmp", "_strnicmp=strncasecmp"],
  extraCflags: ["-include", "limits.h"],
  includes: ["ext/CHMLib"],
  files: [{ dir: "ext/CHMLib", patterns: ["chm_lib.c", "lzx.c"] }],
};

const libdjvu: LibDef = {
  name: "libdjvu",
  alwaysOptimize: true,
  exceptions: true,
  defines: [
    "NEED_JPEG_DECODER", "HAVE_PTHREAD=1", "UNIX=1", "DDJVUAPI=/**/", "MINILISPAPI=/**/", "DEBUGLVL=0",
    "HAS_WCHAR=1", "HAS_WCTYPE=1", "HAS_MBSTATE=1", "HAVE_WCHAR_H=1", "MAX_PATH=1024",
  ],
  includes: ["ext/libdjvu", "ext/libjpeg-turbo"],
  extraCflags: ["-include", "errno.h"],
  files: [
    {
      dir: "ext/libdjvu",
      patterns: [
        "Arrays.cpp", "atomic.cpp", "BSByteStream.cpp", "BSEncodeByteStream.cpp", "ByteStream.cpp",
        "DataPool.cpp", "ddjvuapi.cpp", "debug.cpp", "DjVmDir.cpp", "DjVmDir0.cpp", "DjVmDoc.cpp",
        "DjVmNav.cpp", "DjVuAnno.cpp", "DjVuDocEditor.cpp", "DjVuDocument.cpp", "DjVuDumpHelper.cpp",
        "DjVuErrorList.cpp", "DjVuFile.cpp", "DjVuFileCache.cpp", "DjVuGlobal.cpp", "DjVuGlobalMemory.cpp",
        "DjVuImage.cpp", "DjVuInfo.cpp", "DjVuMessage.cpp", "DjVuMessageLite.cpp", "DjVuNavDir.cpp",
        "DjVuPalette.cpp", "DjVuPort.cpp", "DjVuText.cpp", "DjVuToPS.cpp", "GBitmap.cpp", "GContainer.cpp",
        "GException.cpp", "GIFFManager.cpp", "GMapAreas.cpp", "GOS.cpp", "GPixmap.cpp", "GRect.cpp",
        "GScaler.cpp", "GSmartPointer.cpp", "GString.cpp", "GThreads.cpp", "GUnicode.cpp", "GURL.cpp",
        "IFFByteStream.cpp", "IW44EncodeCodec.cpp", "IW44Image.cpp", "JB2EncodeCodec.cpp", "JB2Image.cpp",
        "JPEGDecoder.cpp", "miniexp.cpp", "MMRDecoder.cpp", "MMX.cpp", "UnicodeByteStream.cpp",
        "XMLParser.cpp", "XMLTags.cpp", "ZPCodec.cpp",
      ],
    },
  ],
};

const mupdf: LibDef = {
  name: "mupdf",
  alwaysOptimize: false,
  extraCflags: ["-include", "time.h", "-fdeclspec"],
  defines: [
    "USE_JPIP", "OPJ_EXPORTS", "HAVE_LCMS2MT=1", "OPJ_STATIC", "SHARE_JPEG", "TOFU_NOTO",
    "TOFU_CJK_LANG", "TOFU_NOTO_SUMATRA", "FZ_ENABLE_SVG=1", "FZ_ENABLE_BROTLI=1", "FZ_ENABLE_BARCODE=0",
    "FZ_ENABLE_JS=0", "FZ_ENABLE_HYPHEN=0", "CMARK_GFM_STATIC_DEFINE",
  ],
  includes: [
    "mupdf/include", "mupdf/generated", "ext/jbig2dec", "ext/libjpeg-turbo",
    "ext/openjpeg/src/lib/openjp2", "mupdf/scripts/freetype", "ext/freetype/include", "ext/mujs",
    "ext/brotli/c/include", "ext/harfbuzz/src", "ext/lcms2/include", "ext/gumbo-parser/src",
    "ext/extract/include", "ext/zlib", "ext/cmark-gfm/src", "ext/cmark-gfm/extensions",
    "src/mupdf",
  ],
  files: [
    { dir: "mupdf/source/cbz", patterns: ["mucbz.c", "muimg.c"] },
    { dir: "src/mupdf", patterns: ["ofd.c", "ofd-crypto.c", "ofd-decrypt.c", "ofd-seal.c"] },
    {
      dir: "mupdf/source/fitz",
      patterns: [
        "archive.c", "bbox-device.c", "bidi.c", "bidi-std.c", "bitmap.c", "brotli.c", "buffer.c",
        "color-fast.c", "color-icc-create.c", "color-lcms.c", "colorspace.c", "compress.c",
        "compressed-buffer.c", "context.c", "crypt-aes.c", "crypt-arc4.c", "crypt-md5.c", "crypt-sha2.c",
        "deskew.c", "device.c", "directory.c", "document.c", "document-all.c", "draw-affine.c",
        "draw-blend.c", "draw-device.c", "draw-edge.c", "draw-edgebuffer.c", "draw-glyph.c", "draw-mesh.c",
        "draw-paint.c", "draw-path.c", "draw-rasterize.c", "draw-scale-simple.c", "draw-unpack.c",
        "encode-basic.c", "encode-fax.c", "encode-jpx.c", "encodings.c", "error.c", "filter-basic.c",
        "filter-brotli.c", "filter-dct.c", "filter-fax.c", "filter-flate.c", "filter-jbig2.c",
        "filter-leech.c", "filter-lzw.c", "filter-predict.c", "filter-sgi.c", "filter-thunder.c", "font.c",
        "ftoa.c", "geometry.c", "getopt.c", "glyph.c", "glyphbox.c", "gz-doc.c", "halftone.c",
        "harfbuzz.c", "hash.c", "heap.c", "hyphen.c", "image.c", "jmemcust.c", "json.c", "link.c",
        "list-device.c", "load-bmp.c", "load-gif.c", "load-jbig2.c", "load-jpeg.c", "load-jpx.c",
        "load-jxr.c", "load-png.c", "load-pnm.c", "load-psd.c", "load-tiff.c", "log.c", "memento.c", "memory.c",
        "noto.c", "options.c", "outline.c", "output.c", "output-cbz.c", "output-csv.c", "output-docx.c",
        "output-jpeg.c", "output-pcl.c", "output-pclm.c", "output-pdfocr.c", "output-png.c",
        "output-pnm.c", "output-ps.c", "output-psd.c", "output-pwg.c", "output-svg.c", "path.c",
        "pixmap.c", "pool.c", "printf.c", "random.c", "skew.c", "separation.c", "shade.c",
        "stext-boxer.c", "stext-classify.c", "stext-device.c", "stext-iterator.c", "stext-output.c", "stext-raft.c", "xmltext-device.c",
        "stext-para.c", "stext-search.c", "stext-table.c", "store.c", "stream-open.c", "stream-read.c",
        "string.c", "strtof.c", "svg-device.c", "test-device.c", "text.c", "text-decoder.c", "time.c",
        "trace-device.c", "track-usage.c", "transition.c", "tree.c", "ucdn.c", "uncfb.c",
        "unlibarchive.c", "subset-cff.c", "subset-ttf.c", "untar.c", "unzip.c", "util.c", "writer.c",
        "xml-write.c", "xml.c", "zip.c",
      ],
    },
    {
      dir: "mupdf/source/html",
      patterns: [
        "css-apply.c", "css-parse.c", "epub-doc.c", "html-doc.c", "html-font.c", "html-layout.c",
        "html-outline.c", "html-parse.c", "md.c", "mobi.c", "office.c", "story-writer.c", "txt.c", "xml-dom.c",
      ],
    },
    {
      dir: "mupdf/source/pdf",
      patterns: [
        "pdf-af.c", "pdf-annot.c", "pdf-appearance.c", "pdf-clean.c", "pdf-clean-file.c", "pdf-cmap.c",
        "pdf-cmap-load.c", "pdf-cmap-parse.c", "pdf-colorspace.c", "pdf-crypt.c", "pdf-device.c",
        "pdf-event.c", "pdf-font.c", "pdf-font-add.c", "pdf-form.c", "pdf-function.c", "pdf-graft.c",
        "pdf-image.c", "pdf-image-rewriter.c", "pdf-interpret.c", "pdf-js.c", "pdf-label.c",
        "pdf-layer.c", "pdf-layout.c", "pdf-lex.c", "pdf-link.c", "pdf-metrics.c", "pdf-nametree.c",
        "pdf-object.c", "pdf-op-buffer.c", "pdf-op-filter.c", "pdf-op-run.c", "pdf-op-vectorize.c",
        "pdf-outline.c", "pdf-page.c", "pdf-parse.c", "pdf-pattern.c", "pdf-recolor.c",
        "pdf-repair.c", "pdf-resources.c", "pdf-run.c", "pdf-shade.c", "pdf-signature.c",
        "pdf-op-color.c", "pdf-shade-recolor.c", "pdf-struct.c", "pdf-store.c", "pdf-stream.c", "pdf-subset.c", "pdf-type3.c", "pdf-unicode.c", "pdf-util.c",
        "pdf-write.c", "pdf-xobject.c", "pdf-xref.c", "pdf-zugferd.c",
      ],
    },
    { dir: "mupdf/source/svg", patterns: ["svg-color.c", "svg-doc.c", "svg-parse.c", "svg-run.c"] },
    {
      dir: "mupdf/source/xps",
      patterns: [
        "xps-common.c", "xps-doc.c", "xps-glyphs.c", "xps-gradient.c", "xps-image.c", "xps-link.c",
        "xps-outline.c", "xps-path.c", "xps-resource.c", "xps-tile.c", "xps-util.c", "xps-zip.c",
      ],
    },
    { dir: "mupdf/source/reflow", patterns: ["*.c"] },
  ],
};

const FONT_FILES = [
  "mupdf/resources/fonts/urw/Dingbats.cff",
  "mupdf/resources/fonts/urw/NimbusMonoPS-Regular.cff",
  "mupdf/resources/fonts/urw/NimbusMonoPS-Italic.cff",
  "mupdf/resources/fonts/urw/NimbusMonoPS-Bold.cff",
  "mupdf/resources/fonts/urw/NimbusMonoPS-BoldItalic.cff",
  "mupdf/resources/fonts/urw/NimbusRoman-Regular.cff",
  "mupdf/resources/fonts/urw/NimbusRoman-Italic.cff",
  "mupdf/resources/fonts/urw/NimbusRoman-Bold.cff",
  "mupdf/resources/fonts/urw/NimbusRoman-BoldItalic.cff",
  "mupdf/resources/fonts/urw/NimbusSans-Regular.cff",
  "mupdf/resources/fonts/urw/NimbusSans-Italic.cff",
  "mupdf/resources/fonts/urw/NimbusSans-Bold.cff",
  "mupdf/resources/fonts/urw/NimbusSans-BoldItalic.cff",
  "mupdf/resources/fonts/urw/StandardSymbolsPS.cff",
  "mupdf/resources/fonts/droid/DroidSansFallbackFull.ttf",
  "mupdf/resources/fonts/sil/CharisSIL.cff",
  "mupdf/resources/fonts/sil/CharisSIL-Bold.cff",
  "mupdf/resources/fonts/sil/CharisSIL-Italic.cff",
  "mupdf/resources/fonts/sil/CharisSIL-BoldItalic.cff",
  "mupdf/resources/fonts/noto/NotoSans-Regular.otf",
  "mupdf/resources/fonts/noto/NotoSansMath-Regular.otf",
  "mupdf/resources/fonts/noto/NotoSansSymbols-Regular.otf",
  "mupdf/resources/fonts/noto/NotoSansSymbols2-Regular.otf",
  "mupdf/resources/fonts/noto/NotoEmoji-Regular.ttf",
  "mupdf/resources/fonts/noto/NotoMusic-Regular.otf",
  "mupdf/resources/fonts/noto/NotoSerif-Regular.otf",
];

function fontSymbolName(path: string): string {
  const ext = extname(path).slice(1);
  const base = basename(path, `.${ext}`).replace(/-/g, "_");
  return `${base}_${ext}`;
}

function buildFontAssembly(outDir: string): string {
  const asmPath = join(outDir, "obj", "fonts", "font_data.s");
  const objPathOut = join(outDir, "obj", "fonts", "font_data.o");
  let text = "";
  for (const font of FONT_FILES) {
    if (!existsSync(font)) continue;
    const name = fontSymbolName(font);
    const size = statSync(font).size;
    text += `.section __TEXT,__const\n`;
    text += `.globl __binary_${name}\n`;
    text += `.p2align 4\n`;
    text += `__binary_${name}:\n`;
    text += `.incbin "${font}"\n`;
    text += `.globl __binary_${name}_size\n`;
    text += `__binary_${name}_size:\n`;
    text += `.long ${size}\n`;
  }
  mkdirSync(dirname(asmPath), { recursive: true });
  let need = !existsSync(asmPath) || !existsSync(objPathOut);
  if (!need) need = readFileSync(asmPath, "utf8") !== text;
  if (need) {
    writeFileSync(asmPath, text);
    const res = Bun.spawnSync([CC, ...ARCH_ARGS, MACOS_MIN, "-c", asmPath, "-o", objPathOut], { stderr: "pipe" });
    if (res.exitCode !== 0) throw new Error(`font assembly failed: ${res.stderr.toString()}`);
  }
  return objPathOut;
}

async function buildLibrary(lib: LibDef, outDir: string, isRelease: boolean): Promise<string> {
  const sources = await resolveSources(lib.files);
  console.log(`Building ${lib.name} (${sources.length} files)...`);
  const optFlags = lib.alwaysOptimize || isRelease ? ["-Os", "-DNDEBUG"] : ["-O0", "-g", "-DDEBUG"];
  const defineFlags = [...lib.defines, ...COMMON_C_DEFINES].map((d) => `-D${d}`);
  const includeFlags = lib.includes.map((d) => `-I${d}`);
  const warnFlags = ["-w"];
  const units: Unit[] = [];
  for (const src of sources) {
    const ext = extname(src).slice(1).toLowerCase();
    const isCpp = ext === "cpp" || ext === "cc";
    const compiler = isCpp ? CXX : CC;
    const langFlags: string[] = [];
    if (isCpp) {
      langFlags.push("-std=c++23");
      if (!lib.rtti) langFlags.push("-fno-rtti");
      if (!lib.exceptions) langFlags.push("-fno-exceptions");
      if (lib.useShortWchar) langFlags.push("-fshort-wchar");
    }
    const obj = objPath(outDir, lib.name, src);
    const args = [
      compiler, ...ARCH_ARGS, MACOS_MIN, ...optFlags, ...defineFlags, ...includeFlags, ...warnFlags, ...langFlags,
      ...(lib.extraCflags ?? []), "-c", src, "-o", obj,
    ];
    units.push({ src, obj, args });
  }
  await compileAll(units, outDir, lib.name);
  return archive(lib.name, outDir, units.map((u) => u.obj));
}

function macCppIncludeFlags(extra: string[] = []): string[] {
  const dirs = [
    "macos/compat/win", "macos/compat", ".", "src", "mupdf/include", "ext/zlib", "ext/lzma/C",
    "ext/unarr", "ext/CHMLib", "ext/libdjvu", "ext/libheif/libheif/api", "ext/libwebp/src",
    "ext/dav1d/include", "ext/synctex", "ext/mujs", "ext/gumbo-parser/src", "ext/extract/include",
    "ext/libarchive", "ext/unrar", "ext/md4c/src",
    ...extra,
  ];
  return dirs.map((d) => `-I${d}`);
}

const MAC_CPP_DEFINES = [
  "UNICODE", "_UNICODE", "_CRT_SECURE_NO_WARNINGS", "DISABLE_DOCUMENT_RESTRICTIONS", "LIBHEIF_STATIC_BUILD",
];

function cppUnits(
  outDir: string,
  lib: string,
  sources: string[],
  extraDefines: string[] = [],
  extraIncludes: string[] = [],
  release = false,
): Unit[] {
  const optFlags = release ? ["-Os", "-DNDEBUG"] : ["-O0", "-g", "-DDEBUG"];
  const defineFlags = [...MAC_CPP_DEFINES, ...extraDefines].map((d) => `-D${d}`);
  const includeFlags = macCppIncludeFlags(extraIncludes);
  const langFlags = ["-std=gnu++23", "-fshort-wchar", "-fno-rtti", "-fno-exceptions"];
  return sources.map((src) => {
    const obj = objPath(outDir, lib, src);
    const isC = extname(src).toLowerCase() === ".c";
    const args = isC
      ? [
          CC, ...ARCH_ARGS, MACOS_MIN, ...optFlags, ...defineFlags, ...includeFlags, "-w", "-include", "stddef.h",
          "-c", src, "-o", obj,
        ]
      : [
          CXX, ...ARCH_ARGS, MACOS_MIN, ...optFlags, ...defineFlags, ...includeFlags, "-w", ...langFlags, "-c", src,
          "-o", obj,
        ];
    return { src, obj, args };
  });
}

interface CoreFiles {
  utils: { compile: string[]; exclude: string[]; replace: string[]; modified: string[] };
  core: { compile: string[]; exclude: string[]; replace: string[]; modified: string[] };
}

function loadCoreFiles(): CoreFiles {
  return JSON.parse(readFileSync("macos/core-files.json", "utf8")) as CoreFiles;
}

async function buildCore(outDir: string, release: boolean): Promise<string> {
  const list = loadCoreFiles();
  const isSource = (p: string) => /\.(cpp|c|cc|mm|m)$/.test(p);
  const sources = [...list.core.compile, ...list.core.modified].filter(isSource);
  const units = cppUnits(outDir, "core", sources, [], [], release);
  await compileAll(units, outDir, "core");
  return archive("sumatra-core-mac", outDir, units.map((u) => u.obj));
}

async function buildCompatAndUtils(outDir: string, release: boolean): Promise<string[]> {
  const list = loadCoreFiles();
  const compatSources: string[] = [];
  const glob = new Glob("macos/compat/*.cpp");
  for await (const p of glob.scan(".")) compatSources.push(p);
  const compatUnits = cppUnits(outDir, "compat", compatSources);
  await compileAll(compatUnits, outDir, "compat");

  const isSource = (p: string) => /\.(cpp|c|cc|mm|m)$/.test(p);
  const utilsSources = [...list.utils.compile, ...list.utils.modified].filter(isSource);
  const utilsUnits = cppUnits(outDir, "utils-mac", utilsSources);
  await compileAll(utilsUnits, outDir, "utils-mac");

  const platformSources: string[] = [];
  const platGlob = new Glob("macos/platform/*.{cpp,mm}");
  for await (const p of platGlob.scan(".")) platformSources.push(p);
  const platformUnits = cppUnits(outDir, "platform", platformSources);
  await compileAll(platformUnits, outDir, "platform");

  const allObjs = [
    ...compatUnits.map((u) => u.obj),
    ...utilsUnits.map((u) => u.obj),
    ...platformUnits.map((u) => u.obj),
  ];
  return [await archive("sumatra-mac-compat", outDir, allObjs)];
}

async function buildHeadless(outDir: string, archives: string[], release: boolean): Promise<void> {
  const mainSrc = "macos/headless/main.cpp";
  const units = cppUnits(outDir, "headless", [mainSrc]);
  await compileAll(units, outDir, "headless");
  const exe = join(outDir, "sumatra-headless");
  const args = [
    CXX, ...ARCH_ARGS, MACOS_MIN, "-o", exe, units[0].obj, ...archives, "-lc++", "-lpthread", "-liconv",
  ];
  const res = await run(args);
  if (!res.ok) {
    console.error(res.stderr.slice(0, 4000));
    throw new Error("headless link failed");
  }
  console.log(`Built ${exe}`);
}

async function buildBridgeAndVerify(outDir: string, release: boolean): Promise<void> {
  const bridgeSources: string[] = [];
  const bridgeGlob = new Glob("macos/bridge/*.cpp");
  for await (const p of bridgeGlob.scan(".")) bridgeSources.push(p);
  const bridgeUnits = cppUnits(outDir, "bridge", bridgeSources, [], [], release);
  await compileAll(bridgeUnits, outDir, "bridge");
  const bridgeArchive = await archive("sumatra-bridge", outDir, bridgeUnits.map((u) => u.obj));

  const verifyUnits = cppUnits(outDir, "verify", ["macos/headless/verify.cpp"], [], [], release);
  await compileAll(verifyUnits, outDir, "verify");
  const exe = join(outDir, "sumatra-core-verify");
  const archives = [
    bridgeArchive,
    join(outDir, "lib", "libsumatra-core-mac.a"),
    join(outDir, "lib", "libsumatra-mac-compat.a"),
    join(outDir, "lib", "libmupdf.a"),
    join(outDir, "lib", "libmupdf-libs.a"),
    join(outDir, "lib", "liblibdjvu.a"),
    join(outDir, "lib", "liblibarchive.a"),
    join(outDir, "lib", "liblibchm.a"),
    join(outDir, "lib", "libmupdf-fonts.a"),
    join(outDir, "lib", "libzlib.a"),
    join(outDir, "lib", "libsumatra-core-mac.a"),
    join(outDir, "lib", "libsumatra-mac-compat.a"),
  ];
  const frameworks = [
    "-framework", "CoreFoundation", "-framework", "CoreGraphics", "-framework", "CoreText", "-framework", "Foundation",
    "-framework", "ImageIO", "-framework", "CoreServices", "-framework", "Security", "-framework", "AppKit",
    "-framework", "AVFoundation",
  ];
  const args = [
    CXX, ...ARCH_ARGS, MACOS_MIN, "-o", exe, verifyUnits[0].obj, ...archives, ...frameworks, "-lc++", "-lpthread",
    "-liconv",
  ];
  const res = await run(args);
  if (!res.ok) {
    console.error(res.stderr);
    throw new Error("core verify link failed");
  }
  console.log(`Built ${exe}`);
}

async function buildVerticalSlice(outDir: string, archives: string[], release: boolean): Promise<void> {
  const sliceSources = ["src/EngineMupdf.cpp", "src/DisplayModel.cpp", "src/HtmlFormatter.cpp"];
  const units = cppUnits(outDir, "slice", sliceSources);
  await compileAll(units, outDir, "slice");
  const dylib = join(outDir, "vertical-slice.dylib");
  const args = [
    CXX, ...ARCH_ARGS, MACOS_MIN, "-dynamiclib", "-Wl,-undefined,dynamic_lookup", "-o", dylib,
    ...units.map((u) => u.obj), ...archives,
  ];
  const res = await run(args);
  if (!res.ok) {
    console.error(res.stderr.slice(0, 4000));
    throw new Error("vertical slice link failed");
  }
  console.log(`Linked ${dylib}`);
}

async function buildFrontend(): Promise<void> {
  if (!existsSync("macos/web/src/main.ts")) return;
  const result = await Bun.build({
    entrypoints: ["macos/web/src/main.ts"],
    outdir: "macos/web",
    target: "browser",
    format: "esm",
    naming: "main.js",
  });
  if (!result.success) {
    for (const log of result.logs) console.error(log.message);
    throw new Error("frontend build failed");
  }
  console.log("Built macos/web/main.js");
}

async function main() {
  const args = Bun.argv.slice(2);
  const release = args.includes("--release");
  const clean = args.includes("--clean");
  const onlyHeadless = args.includes("--headless-only");
  const outDir = release ? "out/macos-rel64" : "out/macos-dbg64";

  await buildFrontend();
  if (clean) rmSync(outDir, { recursive: true, force: true });
  mkdirSync(join(outDir, "obj"), { recursive: true });
  mkdirSync(join(outDir, "lib"), { recursive: true });

  const start = performance.now();
  const archives: string[] = [];
  archives.push(await buildLibrary(zlib, outDir, release));
  archives.push(await buildLibrary(mupdfLibs, outDir, release));
  archives.push(await buildLibrary(mupdf, outDir, release));
  archives.push(await buildLibrary(libdjvu, outDir, release));
  archives.push(await buildLibrary(libarchive, outDir, release));
  archives.push(await buildLibrary(libchm, outDir, release));
  const fontObj = buildFontAssembly(outDir);
  archives.push(await archive("mupdf-fonts", outDir, [fontObj]));

  if (!onlyHeadless) {
    archives.push(...(await buildCompatAndUtils(outDir, release)));
    archives.push(await buildCore(outDir, release));
  }
  archives.sort(() => 0);
  await buildHeadless(outDir, archives, release);
  if (!onlyHeadless) {
    await buildVerticalSlice(outDir, archives, release);
    await buildBridgeAndVerify(outDir, release);
  }

  const elapsed = ((performance.now() - start) / 1000).toFixed(1);
  console.log(`macOS build done in ${elapsed}s`);
}

main().catch((e) => {
  console.error(`Build failed: ${e.message}`);
  process.exit(1);
});
