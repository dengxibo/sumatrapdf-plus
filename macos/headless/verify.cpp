#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "zlib.h"
#include "../bridge/core_api.h"

static uint64_t Fnv1a64(const uint8_t* data, size_t len) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void WriteBe32(uint8_t* dst, uint32_t v) {
    dst[0] = (uint8_t)(v >> 24);
    dst[1] = (uint8_t)(v >> 16);
    dst[2] = (uint8_t)(v >> 8);
    dst[3] = (uint8_t)v;
}

static bool WritePng(const char* path, const CoreTile* tile) {
    if (!path || !tile || !tile->pixels) {
        return false;
    }
    int w = tile->width;
    int h = tile->height;
    size_t rawRow = 1 + (size_t)w * 4;
    size_t rawSize = rawRow * h;
    uint8_t* raw = (uint8_t*)calloc(1, rawSize);
    if (!raw) {
        return false;
    }
    for (int y = 0; y < h; y++) {
        uint8_t* dst = raw + (size_t)y * rawRow;
        dst[0] = 0;
        const uint8_t* src = tile->pixels + (size_t)y * tile->stride;
        for (int x = 0; x < w; x++) {
            dst[1 + x * 4 + 0] = src[x * 4 + 2];
            dst[1 + x * 4 + 1] = src[x * 4 + 1];
            dst[1 + x * 4 + 2] = src[x * 4 + 0];
            dst[1 + x * 4 + 3] = 0xFF;
        }
    }
    uLongf compressedSize = compressBound((uLong)rawSize);
    uint8_t* compressed = (uint8_t*)calloc(1, compressedSize);
    if (!compressed || compress2(compressed, &compressedSize, raw, (uLong)rawSize, Z_BEST_SPEED) != Z_OK) {
        free(raw);
        free(compressed);
        return false;
    }
    FILE* f = fopen(path, "wb");
    if (!f) {
        free(raw);
        free(compressed);
        return false;
    }
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    fwrite(sig, 1, sizeof(sig), f);

    auto writeChunk = [&](const char type[4], const uint8_t* data, uint32_t len) {
        uint8_t lenBe[4];
        WriteBe32(lenBe, len);
        fwrite(lenBe, 1, 4, f);
        fwrite(type, 1, 4, f);
        if (len > 0) {
            fwrite(data, 1, len, f);
        }
        uint32_t crc = (uint32_t)crc32(0L, (const Bytef*)type, 4);
        if (len > 0) {
            crc = (uint32_t)crc32(crc, data, len);
        }
        uint8_t crcBe[4];
        WriteBe32(crcBe, crc);
        fwrite(crcBe, 1, 4, f);
    };

    uint8_t ihdr[13];
    WriteBe32(ihdr + 0, (uint32_t)w);
    WriteBe32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    writeChunk("IHDR", ihdr, sizeof(ihdr));
    writeChunk("IDAT", compressed, (uint32_t)compressedSize);
    writeChunk("IEND", nullptr, 0);
    fclose(f);
    free(raw);
    free(compressed);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: sumatra-core-verify <file> [--png out.png] [--toc] [--text page] [--search query]\n");
        return 2;
    }
    const char* path = argv[1];
    const char* pngPath = nullptr;
    bool showToc = false;
    bool showText = false;
    bool showSearch = false;
    int textPage = 1;
    const char* searchQuery = nullptr;
    const char* settingsGet = nullptr;
    const char* settingsSetKey = nullptr;
    const char* settingsSetValue = nullptr;
    const char* settingsDump = nullptr;
    const char* settingsFont = nullptr;
    const char* settingsRect = nullptr;
    bool settingsSaveOnly = false;
    const char* password = nullptr;
    const char* themeName = nullptr;
    bool themeInfo = false;
    bool showBookmarks = false;
    const char* addBookmark = nullptr;
    const char* addBookmarkName = nullptr;
    int32_t deleteBookmarkPage = 0;
    int32_t geometryPage = 0;
    int32_t statePage = 0;
    const char* stateZoom = nullptr;
    int32_t stateRotation = 0;
    bool showRecent = false;
    bool showSession = false;
    bool showAnnotations = false;
    int32_t addHighlightPage = 0;
    CoreRect addHighlightRect{};
    const char* addHighlightContent = "";
    int32_t addNotePage = 0;
    const char* addNoteContent = "";
    int32_t deleteAnnotId = 0;
    int32_t updateAnnotId = 0;
    const char* updateAnnotContent = nullptr;
    bool saveAnnotations = false;
    bool hasUnsavedAnnotations = false;
    bool ttsEmptyCheck = false;
    bool ttsVoices = false;
    bool showMediaOverlays = false;
    int32_t mediaPlayIndex = -1;
    bool mediaStop = false;
    const char* httpGetUrl = nullptr;
    const char* httpPostUrl = nullptr;
    const char* httpPostBody = nullptr;
    const char* httpDownloadUrl = nullptr;
    const char* httpDownloadPath = nullptr;
    const char* updateCheckUrl = nullptr;
    const char* updateCurrent = nullptr;
    const char* httpHeaders = nullptr;
    bool ocrStatus = false;
    bool ocrDownload = false;
    int32_t ocrPage = 0;
    float ocrScale = 2.f;
    int32_t imagePage = 0;
    const char* imageDest = nullptr;
    CoreImageSaveOptions imageOpts{};
    bool crashTest = false;
    bool crashLogs = false;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--png") == 0 && i + 1 < argc) {
            pngPath = argv[++i];
        } else if (strcmp(argv[i], "--toc") == 0) {
            showToc = true;
        } else if (strcmp(argv[i], "--text") == 0) {
            showText = true;
            if (i + 1 < argc) {
                textPage = atoi(argv[++i]);
                if (textPage < 1) {
                    textPage = 1;
                }
            }
        } else if (strcmp(argv[i], "--search") == 0 && i + 1 < argc) {
            showSearch = true;
            searchQuery = argv[++i];
        } else if (strcmp(argv[i], "--settings-get") == 0 && i + 1 < argc) {
            settingsGet = argv[++i];
        } else if (strcmp(argv[i], "--settings-set") == 0 && i + 2 < argc) {
            settingsSetKey = argv[++i];
            settingsSetValue = argv[++i];
        } else if (strcmp(argv[i], "--settings-dump") == 0) {
            settingsDump = "1";
        } else if (strcmp(argv[i], "--settings-resolve-font") == 0 && i + 1 < argc) {
            settingsFont = argv[++i];
        } else if (strcmp(argv[i], "--settings-get-rect") == 0 && i + 1 < argc) {
            settingsRect = argv[++i];
        } else if (strcmp(argv[i], "--settings-save") == 0) {
            settingsSaveOnly = true;
        } else if (strcmp(argv[i], "--password") == 0 && i + 1 < argc) {
            password = argv[++i];
        } else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) {
            themeName = argv[++i];
        } else if (strcmp(argv[i], "--theme-info") == 0) {
            themeInfo = true;
        } else if (strcmp(argv[i], "--bookmarks") == 0) {
            showBookmarks = true;
        } else if (strcmp(argv[i], "--add-bookmark") == 0 && i + 2 < argc) {
            addBookmark = argv[++i];
            addBookmarkName = argv[++i];
        } else if (strcmp(argv[i], "--delete-bookmark") == 0 && i + 1 < argc) {
            deleteBookmarkPage = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--geometry") == 0 && i + 1 < argc) {
            geometryPage = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--state-save") == 0 && i + 3 < argc) {
            statePage = atoi(argv[++i]);
            stateZoom = argv[++i];
            stateRotation = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--recent") == 0) {
            showRecent = true;
        } else if (strcmp(argv[i], "--session") == 0) {
            showSession = true;
        } else if (strcmp(argv[i], "--annotations") == 0) {
            showAnnotations = true;
        } else if (strcmp(argv[i], "--add-highlight") == 0 && i + 5 < argc) {
            addHighlightPage = atoi(argv[++i]);
            addHighlightRect.x = (float)atof(argv[++i]);
            addHighlightRect.y = (float)atof(argv[++i]);
            addHighlightRect.width = (float)atof(argv[++i]);
            addHighlightRect.height = (float)atof(argv[++i]);
            addHighlightContent = argv[++i];
        } else if (strcmp(argv[i], "--add-note") == 0 && i + 2 < argc) {
            addNotePage = atoi(argv[++i]);
            addNoteContent = argv[++i];
        } else if (strcmp(argv[i], "--delete-annotation") == 0 && i + 1 < argc) {
            deleteAnnotId = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--update-annotation") == 0 && i + 2 < argc) {
            updateAnnotId = atoi(argv[++i]);
            updateAnnotContent = argv[++i];
        } else if (strcmp(argv[i], "--save-annotations") == 0) {
            saveAnnotations = true;
        } else if (strcmp(argv[i], "--annotations-dirty") == 0) {
            hasUnsavedAnnotations = true;
        } else if (strcmp(argv[i], "--tts-check") == 0) {
            ttsEmptyCheck = true;
        } else if (strcmp(argv[i], "--tts-voices") == 0) {
            ttsVoices = true;
        } else if (strcmp(argv[i], "--media-overlays") == 0) {
            showMediaOverlays = true;
        } else if (strcmp(argv[i], "--media-play") == 0 && i + 1 < argc) {
            mediaPlayIndex = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--media-stop") == 0) {
            mediaStop = true;
        } else if (strcmp(argv[i], "--http-get") == 0 && i + 1 < argc) {
            httpGetUrl = argv[++i];
        } else if (strcmp(argv[i], "--http-post") == 0 && i + 2 < argc) {
            httpPostUrl = argv[++i];
            httpPostBody = argv[++i];
        } else if (strcmp(argv[i], "--http-download") == 0 && i + 2 < argc) {
            httpDownloadUrl = argv[++i];
            httpDownloadPath = argv[++i];
        } else if (strcmp(argv[i], "--http-headers") == 0 && i + 1 < argc) {
            httpHeaders = argv[++i];
        } else if (strcmp(argv[i], "--crash-test") == 0) {
            crashTest = true;
        } else if (strcmp(argv[i], "--crash-logs") == 0) {
            crashLogs = true;
        } else if (strcmp(argv[i], "--ocr-status") == 0) {
            ocrStatus = true;
        } else if (strcmp(argv[i], "--ocr-download") == 0) {
            ocrDownload = true;
        } else if (strcmp(argv[i], "--ocr-page") == 0 && i + 1 < argc) {
            ocrPage = atoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                ocrScale = (float)atof(argv[++i]);
            }
        } else if (strcmp(argv[i], "--save-image") == 0 && i + 8 < argc) {
            imagePage = atoi(argv[++i]);
            imageDest = argv[++i];
            imageOpts.format = atoi(argv[++i]);
            imageOpts.scale = (float)atof(argv[++i]);
            imageOpts.cropX = (float)atof(argv[++i]);
            imageOpts.cropY = (float)atof(argv[++i]);
            imageOpts.cropW = (float)atof(argv[++i]);
            imageOpts.cropH = (float)atof(argv[++i]);
            imageOpts.quality = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--update-check") == 0 && i + 1 < argc) {
            updateCheckUrl = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                updateCurrent = argv[++i];
            }
        }
    }

    if (core_init() != CORE_OK) {
        fprintf(stderr, "core_init failed\n");
        return 1;
    }
    int32_t settingsRes = settings_load();
    printf("settings.load=%s\n", settingsRes == CORE_OK ? "OK" : "FAIL");
    if (settingsSetKey && settingsSetValue) {
        int32_t r = settings_set_string(settingsSetKey, settingsSetValue);
        printf("settings.set=%s\n", r == CORE_OK ? "OK" : "FAIL");
        int32_t sr = settings_save();
        printf("settings.save=%s\n", sr == CORE_OK ? "OK" : "FAIL");
    }
    if (settingsSaveOnly) {
        int32_t sr = settings_save();
        printf("settings.save=%s\n", sr == CORE_OK ? "OK" : "FAIL");
    }
    if (settingsGet) {
        char* v = settings_get_string(settingsGet);
        printf("settings.%s=%s\n", settingsGet, v ? v : "");
        core_free(v);
    }
    if (settingsDump) {
        const char* strKeys[] = {"Theme", "UiLanguage", "TreeFontName", "DocumentColorMode", nullptr};
        for (int i = 0; strKeys[i]; i++) {
            char* v = settings_get_string(strKeys[i]);
            printf("settings.%s=%s\n", strKeys[i], v ? v : "");
            core_free(v);
        }
        const char* rectKeys[] = {"WindowPos", "SearchUIWindowPos", nullptr};
        for (int i = 0; rectKeys[i]; i++) {
            CoreRect rc{};
            int32_t rr = settings_get_rect(rectKeys[i], &rc);
            printf("settings.rect.%s=%d %.0f,%.0f,%.0f,%.0f\n", rectKeys[i], rr, rc.x, rc.y, rc.width, rc.height);
        }
    }
    if (settingsFont) {
        char* resolved = settings_resolve_font(settingsFont);
        printf("settings.font=%s -> %s\n", settingsFont, resolved ? resolved : "");
        core_free(resolved);
    }
    if (settingsRect) {
        CoreRect rc{};
        int32_t rr = settings_get_rect(settingsRect, &rc);
        printf("settings.rect=%d %.0f,%.0f,%.0f,%.0f\n", rr, rc.x, rc.y, rc.width, rc.height);
    }
    if (themeName) {
        int32_t tr = theme_set(themeName);
        printf("theme.set=%s\n", tr == CORE_OK ? "OK" : "FAIL");
    }
    if (themeInfo) {
        CoreThemeInfo ti{};
        int32_t tr = theme_get_info(&ti);
        printf("theme.info=%d name=%s dark=%d bg=%06x surface=%06x text=%06x pageBg=%06x pageText=%06x\n", tr, ti.name,
               ti.isDark, ti.background, ti.surface, ti.text, ti.pageBackground, ti.pageText);
    }
    if (showRecent) {
        CoreRecentFiles rf{};
        int32_t rr = recent_files_get(&rf);
        printf("recent=%d count=%d\n", rr, rf.count);
        for (int i = 0; i < rf.count; i++) {
            printf("recent[%d]=%s page=%d zoom=%s rot=%d open=%d fav=%d\n", i, rf.items[i].path, rf.items[i].pageNo,
                   rf.items[i].zoom, rf.items[i].rotation, rf.items[i].openCount, rf.items[i].favoriteCount);
        }
        core_free_recent_files(&rf);
    }
    if (showSession) {
        CoreSession sess{};
        int32_t sr = session_get(&sess);
        printf("session=%d count=%d active=%d\n", sr, sess.count, sess.activeIndex);
        for (int i = 0; i < sess.count; i++) {
            printf("session[%d]=%s page=%d zoom=%s rot=%d\n", i, sess.tabs[i].path, sess.tabs[i].pageNo,
                   sess.tabs[i].zoom, sess.tabs[i].rotation);
        }
        core_free_session(&sess);
    }

    int32_t docId = 0;
    int32_t r = password ? doc_open_with_password(path, password, &docId) : doc_open(path, &docId);
    if (r != CORE_OK) {
        fprintf(stderr, "doc_open failed: %d (%s)\n", r, core_last_error());
        core_shutdown();
        return 1;
    }
    for (int waited = 0; waited < 200; waited++) {
        int32_t loading = doc_is_loading(docId);
        if (loading <= 0) {
            break;
        }
        usleep(10 * 1000);
    }
    CoreDocMeta meta{};
    r = doc_get_meta(docId, &meta);
    if (r != CORE_OK) {
        fprintf(stderr, "doc_get_meta failed: %d\n", r);
        core_shutdown();
        return 1;
    }
    printf("path=%s\n", meta.filePath);
    printf("pages=%d\n", meta.pageCount);
    printf("title=%s\n", meta.title);
    printf("author=%s\n", meta.author);
    printf("encrypted=%d\n", meta.passwordProtected);

    CorePageSize ps{};
    r = doc_get_page_size(docId, 1, &ps);
    printf("page1.size=%.2fx%.2f\n", ps.width, ps.height);

    CoreTile tile{};
    r = render_tile(docId, 1, 1.0f, 0, 0, 0, 0, 0, &tile);
    if (r != CORE_OK) {
        fprintf(stderr, "render_tile failed: %d\n", r);
        core_shutdown();
        return 1;
    }
    uint64_t hash = Fnv1a64(tile.pixels, (size_t)tile.stride * tile.height);
    printf("bitmap=%dx%d stride=%d hash=%016llx\n", tile.width, tile.height, tile.stride, (unsigned long long)hash);
    if (pngPath) {
        bool ok = WritePng(pngPath, &tile);
        printf("png=%s %s\n", pngPath, ok ? "OK" : "FAIL");
    }
    core_free_tile(&tile);

    if (showToc) {
        CoreToc toc{};
        r = doc_get_toc(docId, &toc);
        printf("toc.count=%d\n", r == CORE_OK ? toc.count : -1);
        if (r == CORE_OK) {
            for (int i = 0; i < toc.count; i++) {
                printf("toc[%d] depth=%d page=%d title=%s\n", i, toc.items[i].depth, toc.items[i].pageNo,
                       toc.items[i].title ? toc.items[i].title : "");
            }
            core_free_toc(&toc);
        }
    }

    if (showText) {
        char* text = nullptr;
        int32_t len = 0;
        r = doc_get_text_page(docId, textPage, &text, &len);
        printf("text.page=%d status=%d len=%d\n", textPage, r, len);
        if (r == CORE_OK && text) {
            printf("text=%s\n", text);
            core_free(text);
        }
    }

    if (showSearch && searchQuery) {
        r = search_begin(docId, searchQuery, 0, 0, 1);
        printf("search.begin=%d\n", r);
        if (r == CORE_OK) {
            int hits = 0;
            for (;;) {
                int32_t pageNo = 0;
                CoreRect rect{};
                int32_t nr = search_next(docId, &pageNo, &rect);
                if (nr != CORE_OK) {
                    break;
                }
                printf("search.hit[%d] page=%d rect=%.1f,%.1f,%.1f,%.1f\n", hits, pageNo, rect.x, rect.y, rect.width,
                       rect.height);
                hits++;
                if (hits >= 20) {
                    break;
                }
            }
            printf("search.hits=%d\n", hits);
            search_end(docId);
        }
    }

    if (geometryPage > 0) {
        CoreTextGeometry geo{};
        int32_t gr = doc_get_text_geometry(docId, geometryPage, &geo);
        printf("geometry=%d chars=%d bytes=%d text=%s\n", gr, geo.charCount, geo.textLen, geo.text ? geo.text : "");
        if (gr == CORE_OK && geo.charCount > 0) {
            const CoreCharBox& b = geo.chars[0];
            printf("geometry.first=offset=%d len=%d rect=%.1f,%.1f,%.1f,%.1f\n", b.byteOffset, b.byteLength, b.rect.x,
                   b.rect.y, b.rect.width, b.rect.height);
        }
        core_free_text_geometry(&geo);
        char* label = nullptr;
        int32_t lr = doc_get_page_label(docId, geometryPage, &label);
        printf("pageLabel=%d %s\n", lr, label ? label : "");
        core_free(label);
    }
    if (addBookmark && addBookmarkName) {
        int32_t br = doc_add_bookmark(docId, atoi(addBookmark), addBookmarkName);
        printf("bookmark.add=%d\n", br);
    }
    if (deleteBookmarkPage > 0) {
        int32_t dr = doc_delete_bookmark(docId, deleteBookmarkPage);
        printf("bookmark.delete=%d\n", dr);
    }
    if (showBookmarks) {
        CoreBookmarks bm{};
        int32_t br = doc_get_bookmarks(docId, &bm);
        printf("bookmarks=%d count=%d\n", br, bm.count);
        for (int i = 0; i < bm.count; i++) {
            printf("bookmark[%d]=page:%d name:%s label:%s\n", i, bm.items[i].pageNo, bm.items[i].name,
                   bm.items[i].pageLabel);
        }
        core_free_bookmarks(&bm);
    }
    if (statePage > 0 && stateZoom) {
        CorePageState st{};
        st.pageNo = statePage;
        snprintf(st.zoom, sizeof(st.zoom), "%s", stateZoom);
        st.rotation = stateRotation;
        int32_t sr = doc_save_state(docId, &st);
        printf("state.save=%d\n", sr);
        printf("state.persist=%s\n", settings_save() == CORE_OK ? "OK" : "FAIL");
    }
    {
        CorePageState st{};
        int32_t sr = doc_get_saved_state(docId, &st);
        printf("state=%d page=%d zoom=%s rot=%d\n", sr, st.pageNo, st.zoom, st.rotation);
    }
    if (showRecent) {
        CoreRecentFiles rf{};
        recent_files_get(&rf);
        printf("recent.after.count=%d\n", rf.count);
        core_free_recent_files(&rf);
    }

    if (addHighlightPage > 0) {
        CoreAnnotationCreate create{};
        create.pageNo = addHighlightPage;
        create.type = 8;
        create.color = CORE_ANNOT_COLOR_UNSET;
        create.rects = &addHighlightRect;
        create.rectCount = 1;
        create.content = addHighlightContent;
        int32_t annotId = 0;
        int32_t ar = doc_add_annotation(docId, &create, &annotId);
        printf("annotation.add=%d id=%d\n", ar, annotId);
    }
    if (addNotePage > 0) {
        CoreRect rect{20.f, 20.f, 18.f, 18.f};
        CoreAnnotationCreate create{};
        create.pageNo = addNotePage;
        create.type = 0;
        create.color = CORE_ANNOT_COLOR_UNSET;
        create.rects = &rect;
        create.rectCount = 1;
        create.content = addNoteContent;
        int32_t annotId = 0;
        int32_t ar = doc_add_annotation(docId, &create, &annotId);
        printf("annotation.add=%d id=%d\n", ar, annotId);
    }
    if (updateAnnotId > 0) {
        int32_t ur = doc_update_annotation(docId, updateAnnotId, updateAnnotContent, CORE_ANNOT_COLOR_UNSET);
        printf("annotation.update=%d\n", ur);
    }
    if (deleteAnnotId > 0) {
        int32_t dr = doc_delete_annotation(docId, deleteAnnotId);
        printf("annotation.delete=%d\n", dr);
    }
    if (saveAnnotations) {
        int32_t sr = doc_save_annotations(docId);
        printf("annotations.save=%d\n", sr);
    }
    if (hasUnsavedAnnotations) {
        int32_t dirty = doc_has_unsaved_annotations(docId);
        printf("annotations.dirty=%d\n", dirty);
    }
    if (showAnnotations) {
        CoreAnnotations annots{};
        int32_t ar = doc_get_annotations(docId, &annots);
        printf("annotations=%d count=%d\n", ar, annots.count);
        for (int i = 0; i < annots.count; i++) {
            const CoreAnnotation& a = annots.items[i];
            printf(
                "annot[%d]=id:%d page:%d type:%d color:%06x bounds:%.1f,%.1f,%.1f,%.1f rects:%d content:%s author:%s\n",
                i, a.id, a.pageNo, a.type, a.color, a.bounds.x, a.bounds.y, a.bounds.width, a.bounds.height,
                a.rectCount, a.content ? a.content : "", a.author ? a.author : "");
        }
        core_free_annotations(&annots);
    }

    if (ttsEmptyCheck) {
        int32_t r = tts_start("", "", 1.f, 0);
        printf("tts.startEmpty=%d state=%d stop=%d\n", r, tts_get_state(), tts_stop());
    }
    if (ttsVoices) {
        char* voices = tts_get_voices_json();
        printf("tts.voices=%s\n", voices ? voices : "null");
        free(voices);
    }
    if (showMediaOverlays) {
        CoreMediaOverlay ov{};
        int32_t r = doc_get_media_overlays(docId, &ov);
        printf("media.result=%d count=%d\n", r, ov.count);
        for (int i = 0; i < ov.count; i++) {
            const CoreMediaOverlayPar& p = ov.items[i];
            printf("media[%d]=index:%d spine:%d begin:%d end:%d text:%s fragment:%s audio:%s\n", i, p.index,
                   p.spineIndex, p.clipBeginMs, p.clipEndMs, p.textPath ? p.textPath : "",
                   p.textFragment ? p.textFragment : "", p.audioPath ? p.audioPath : "");
        }
        core_free_media_overlays(&ov);
    }
    if (mediaPlayIndex >= 0) {
        int32_t r = media_overlay_play(docId, mediaPlayIndex, 1.f);
        printf("media.play=%d\n", r);
    }
    if (mediaStop) {
        printf("media.stop=%d\n", media_overlay_stop());
    }
    if (httpGetUrl) {
        CoreHttpResponse resp{};
        int32_t r = http_request(httpGetUrl, "GET", httpHeaders, nullptr, 10000, &resp);
        printf("http.get=%d status=%d bodyLen=%d error=%s\n", r, resp.status, resp.bodyLen,
               resp.error ? resp.error : "");
        printf("http.body=%s\n", resp.body ? resp.body : "");
        core_free_http_response(&resp);
    }
    if (httpPostUrl) {
        CoreHttpResponse resp{};
        const char* headers = httpHeaders ? httpHeaders : "{\"Content-Type\":\"application/json\"}";
        int32_t r = http_request(httpPostUrl, "POST", headers, httpPostBody, 10000, &resp);
        printf("http.post=%d status=%d bodyLen=%d error=%s\n", r, resp.status, resp.bodyLen,
               resp.error ? resp.error : "");
        printf("http.post.body=%s\n", resp.body ? resp.body : "");
        core_free_http_response(&resp);
    }
    if (httpDownloadUrl && httpDownloadPath) {
        CoreHttpResponse resp{};
        int32_t r = http_download_file(httpDownloadUrl, httpDownloadPath, 10000, &resp);
        printf("http.download=%d status=%d error=%s\n", r, resp.status, resp.error ? resp.error : "");
        core_free_http_response(&resp);
    }
    if (crashTest) {
        raise(SIGSEGV);
    }
    if (crashLogs) {
        CoreCrashLogs logs{};
        int32_t r = crash_logs_list(&logs);
        printf("crash.list=%d count=%d dir=%s\n", r, logs.count, logs.dir ? logs.dir : "");
        for (int i = 0; i < logs.count; i++) {
            printf("crash[%d]=%s\n", i, logs.names[i]);
        }
        if (logs.count > 0) {
            char* text = crash_logs_read(logs.names[logs.count - 1]);
            printf("crash.content=%s\n", text ? text : "");
            free(text);
        }
        core_free_crash_logs(&logs);
    }
    if (imagePage > 0 && imageDest) {
        int32_t r = doc_save_page_image(docId, imagePage, &imageOpts, imageDest);
        printf("image.save=%d error=%s\n", r, core_last_error());
    }
    if (ocrStatus) {
        CoreOcrStatus st{};
        int32_t r = ocr_get_status(&st);
        printf("ocr.status=%d modelsReady=%d runtimeReady=%d missingCount=%d dir=%s missing=%s error=%s\n", r,
               st.modelsReady, st.runtimeReady, st.missingCount, st.dir ? st.dir : "", st.missing ? st.missing : "",
               st.error ? st.error : "");
        core_free_ocr_status(&st);
    }
    if (ocrDownload) {
        int32_t r = ocr_download_models();
        printf("ocr.download=%d error=%s\n", r, core_last_error());
    }
    if (ocrPage > 0) {
        CoreOcrResult res{};
        int32_t r = ocr_recognize_page(docId, ocrPage, ocrScale, &res);
        printf("ocr.recognize=%d count=%d error=%s\n", r, res.count, core_last_error());
        for (int i = 0; i < res.count; i++) {
            const CoreOcrLine& line = res.lines[i];
            printf("ocr.line[%d]=text:%s rect:%.1f,%.1f,%.1f,%.1f\n", i, line.text ? line.text : "", line.rect.x,
                   line.rect.y, line.rect.width, line.rect.height);
        }
        core_free_ocr_result(&res);
    }
    if (updateCheckUrl) {
        CoreUpdateInfo info{};
        int32_t r = update_check_fetch(updateCheckUrl, updateCurrent, &info);
        printf("update.rc=%d hasUpdate=%d current=%s latest=%s url=%s notes=%s notesZh=%s error=%s\n", r,
               info.hasUpdate, info.currentVersion ? info.currentVersion : "",
               info.latestVersion ? info.latestVersion : "", info.downloadUrl ? info.downloadUrl : "",
               info.notes ? info.notes : "", info.notesZh ? info.notesZh : "", core_last_error());
        core_free_update_info(&info);
    }

    doc_close(docId);
    core_shutdown();
    return 0;
}
