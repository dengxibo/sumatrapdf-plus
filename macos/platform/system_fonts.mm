#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/GdiPlusUtil.h"
#include "EbookInstalledFonts.h"
#include "coretext_shim.h"

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/ucdn.h>
}

#include <stdlib.h>

static char gCjkFamily[128] = "Source Han Serif SC";
static char gCjkFile[1024] = "";
static char gLatinFamily[128] = "Literata";

static bool HasCjkCodepoint(const char* s) {
    const u8* p = (const u8*)s;
    while (*p) {
        uint32_t cp = 0;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xE0) == 0xC0) {
            cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F);
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            p += 3;
        } else {
            cp = ((*p & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
            p += 4;
        }
        if ((cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
            (cp >= 0x3040 && cp <= 0x30FF) || (cp >= 0xF900 && cp <= 0xFAFF)) {
            return true;
        }
    }
    return false;
}

bool FontFamilyNameHasCjkScript(const char* family) {
    return HasCjkCodepoint(family);
}

const char* GetInstalledCjkFontMenuLabel(const char* family) {
    return family;
}

static bool IsKnownCjkFamily(const char* name) {
    static const char* prefixes[] = {
        "PingFang", "Songti", "Heiti", "Hiragino", "Yu", "Kaiti", "ST", "Apple SD Gothic", "AppleMyungjo",
        "Noto Serif CJK", "Noto Sans CJK", "Noto Serif SC", "Noto Sans SC", "Source Han", "Nanum", "Baoli",
        "Libian", "Weibei", "Xingkai", "Yuppy", "HanziPen", "Hannotate", "Lantinghei", "LiSong", "Wawati",
        "STFangsong", "STSong", "STKaiti", "STHeiti", "STXihei", "MingLiU", "PMingLiU", nullptr,
    };
    for (int i = 0; prefixes[i]; i++) {
        if (str::StartsWithI(name, prefixes[i])) {
            return true;
        }
    }
    return false;
}

struct CollectCtx {
    bool wantCjk;
    Vec<char*>* families;
};

static void CollectFamilyCallback(const char* name, void* userData) {
    auto* ctx = (CollectCtx*)userData;
    bool isCjk = HasCjkCodepoint(name) || IsKnownCjkFamily(name);
    if (isCjk != ctx->wantCjk) {
        return;
    }
    ctx->families->Append(str::Dup(name));
}

static void CollectInstalledFontFamilies(bool wantCjk, Vec<char*>* families) {
    if (!families) {
        return;
    }
    CollectCtx ctx{wantCjk, families};
    MacShimEnumerateFamilies(CollectFamilyCallback, &ctx);
}

void CollectInstalledLatinFontFamilies(Vec<char*>* families) {
    CollectInstalledFontFamilies(false, families);
}

void CollectInstalledCjkFontFamilies(Vec<char*>* families) {
    CollectInstalledFontFamilies(true, families);
}

extern "C" void sumatra_set_ebook_font_config(const char* cjk_family, const char* cjk_file) {
    if (cjk_family && cjk_family[0]) {
        str::BufSet(gCjkFamily, sizeof(gCjkFamily), cjk_family);
    } else {
        str::BufSet(gCjkFamily, sizeof(gCjkFamily), "Source Han Serif SC");
    }
    gCjkFile[0] = 0;
    if (cjk_file && cjk_file[0]) {
        bool hasSep = strchr(cjk_file, '/') != nullptr || strchr(cjk_file, '\\') != nullptr;
        if (!hasSep && strstr(cjk_file, "..") == nullptr) {
            str::BufSet(gCjkFile, sizeof(gCjkFile), cjk_file);
        }
    }
}

void ConfigureBundledReaderLatinFont(const char* familyName) {
    const char* family = (familyName && familyName[0]) ? familyName : "Literata";
    str::BufSet(gLatinFamily, sizeof(gLatinFamily), family);
}

void ConfigureBundledReaderCjkFont(const char* familyName, const char* fileName) {
    const char* family = (familyName && familyName[0]) ? familyName : "Source Han Serif SC";
    ConfigureBundledReaderLatinFont(nullptr);
    sumatra_set_ebook_font_config(family, fileName);
}

void ResetBundledReaderFonts() {
}

void InstallBundledReaderFonts() {
}

static fz_font* LoadFontFromPath(fz_context* ctx, const char* path, const char* name) {
    if (!path || !path[0] || !file::Exists(path)) {
        return nullptr;
    }
    fz_font* font = nullptr;
    fz_try(ctx) {
        font = fz_new_font_from_file(ctx, name, path, 0, 0);
    }
    fz_catch(ctx) {
        font = nullptr;
    }
    return font;
}

static fz_font* LoadFontByFamily(fz_context* ctx, const WCHAR* family, bool bold, bool italic) {
    if (!family || !family[0]) {
        return nullptr;
    }
    char path[PATH_MAX];
    int len = str::Len(family);
    if (!MacShimFontFilePath((const uint16_t*)family, len, bold ? 1 : 0, italic ? 1 : 0, path, sizeof(path))) {
        return nullptr;
    }
    return LoadFontFromPath(ctx, path, nullptr);
}

static fz_font* LoadSystemFont(fz_context* ctx, const char* name, int bold, int italic, int) {
    TempWStr wname = ToWStrTemp(name);
    return LoadFontByFamily(ctx, wname, bold != 0, italic != 0);
}

static const WCHAR* CjkFamilyForOrdering(int ordering, int serif) {
    switch (ordering) {
        case FZ_ADOBE_GB:
            return serif ? L"Songti SC" : L"PingFang SC";
        case FZ_ADOBE_CNS:
            return serif ? L"Songti TC" : L"PingFang TC";
        case FZ_ADOBE_JAPAN:
            return serif ? L"Hiragino Mincho ProN" : L"Hiragino Sans";
        case FZ_ADOBE_KOREA:
            return serif ? L"AppleMyungjo" : L"Apple SD Gothic Neo";
        default:
            break;
    }
    return nullptr;
}

static fz_font* LoadCjkFont(fz_context* ctx, const char* name, int ordering, int serif) {
    if (gCjkFile[0]) {
        TempStr path = GetPathInExeDirTemp(gCjkFile);
        fz_font* font = LoadFontFromPath(ctx, path, name);
        if (font) {
            return font;
        }
    }
    if (gCjkFamily[0]) {
        TempWStr fam = ToWStrTemp(gCjkFamily);
        fz_font* font = LoadFontByFamily(ctx, fam, false, false);
        if (font) {
            return font;
        }
    }
    const WCHAR* fam = CjkFamilyForOrdering(ordering, serif);
    if (fam) {
        fz_font* font = LoadFontByFamily(ctx, fam, false, false);
        if (font) {
            return font;
        }
    }
    return LoadFontByFamily(ctx, L"PingFang SC", false, false);
}

static const WCHAR* FamilyForFallbackScript(int script) {
    switch (script) {
        case UCDN_SCRIPT_HAN:
            return L"PingFang SC";
        case UCDN_SCRIPT_HIRAGANA:
        case UCDN_SCRIPT_KATAKANA:
            return L"Hiragino Sans";
        case UCDN_SCRIPT_HANGUL:
            return L"Apple SD Gothic Neo";
        case UCDN_SCRIPT_ARABIC:
            return L"Geeza Pro";
        case UCDN_SCRIPT_HEBREW:
            return L"Lucida Grande";
        case UCDN_SCRIPT_DEVANAGARI:
            return L"Kohinoor Devanagari";
        case UCDN_SCRIPT_THAI:
            return L"Thonburi";
        case UCDN_SCRIPT_BENGALI:
            return L"Bangla Sangam MN";
        case UCDN_SCRIPT_TAMIL:
            return L"Tamil Sangam MN";
        case UCDN_SCRIPT_TELUGU:
            return L"Telugu Sangam MN";
        case UCDN_SCRIPT_GUJARATI:
            return L"Gujarati Sangam MN";
        case UCDN_SCRIPT_GURMUKHI:
            return L"Gurmukhi MN";
        case UCDN_SCRIPT_KANNADA:
            return L"Kannada Sangam MN";
        case UCDN_SCRIPT_MALAYALAM:
            return L"Malayalam Sangam MN";
        case UCDN_SCRIPT_ORIYA:
            return L"Oriya Sangam MN";
        case UCDN_SCRIPT_SINHALA:
            return L"Sinhala Sangam MN";
        case UCDN_SCRIPT_ETHIOPIC:
            return L"Kefa";
        case UCDN_SCRIPT_ARMENIAN:
            return L"Mshtakan";
        case UCDN_SCRIPT_GEORGIAN:
            return L"Kefa";
        case UCDN_SCRIPT_CYRILLIC:
        case UCDN_SCRIPT_GREEK:
            return L"Times";
        default:
            return L"Helvetica";
    }
}

static fz_font* LoadFallbackFont(fz_context* ctx, int script, int, int serif, int bold, int italic) {
    const WCHAR* family = FamilyForFallbackScript(script);
    fz_font* font = LoadFontByFamily(ctx, family, bold != 0, italic != 0);
    if (font) {
        return font;
    }
    if (script == UCDN_SCRIPT_HAN) {
        return LoadFontByFamily(ctx, serif ? L"Songti SC" : L"PingFang SC", bold != 0, italic != 0);
    }
    return nullptr;
}

extern "C" void install_load_windows_font_funcs(fz_context* ctx) {
    fz_install_load_system_font_funcs(ctx, LoadSystemFont, LoadCjkFont, LoadFallbackFont);
}
