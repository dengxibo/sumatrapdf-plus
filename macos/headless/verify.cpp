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

    int32_t docId = 0;
    int32_t r = doc_open(path, &docId);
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

    doc_close(docId);
    core_shutdown();
    return 0;
}
