#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "AppTools.h"
#include "Settings.h"
#include "GlobalPrefs.h"
#include "coretext_shim.h"
#include "settings_mac.h"

#include <unistd.h>

namespace {

constexpr const char* kAppDataDirName = "SumatraPDF Plus";
constexpr const char* kDefaultUiFont = "PingFang SC";
char* gAppDataDir = nullptr;

void GetMainScreenVisibleRect(int* x, int* y, int* width, int* height) {
    MacShimMainScreenVisibleRect(x, y, width, height);
}

void NormalizeWindowRect(Rect& rect, int defaultWidth, int defaultHeight) {
    int screenX = 0;
    int screenY = 0;
    int screenW = 0;
    int screenH = 0;
    GetMainScreenVisibleRect(&screenX, &screenY, &screenW, &screenH);
    if (rect.dx > 0 && rect.dy > 0) {
        int left = rect.x > screenX ? rect.x : screenX;
        int top = rect.y > screenY ? rect.y : screenY;
        int right = rect.x + rect.dx < screenX + screenW ? rect.x + rect.dx : screenX + screenW;
        int bottom = rect.y + rect.dy < screenY + screenH ? rect.y + rect.dy : screenY + screenH;
        if (right - left >= 200 && bottom - top >= 150) {
            rect = Rect(left, top, right - left, bottom - top);
            return;
        }
    }
    int w = defaultWidth < screenW ? defaultWidth : screenW;
    int h = defaultHeight < screenH ? defaultHeight : screenH;
    rect = Rect(screenX + (screenW - w) / 2, screenY + (screenH - h) / 2, w, h);
}

bool IsAliasedUiFont(const char* name) {
    static const char* aliases[] = {
        "Microsoft YaHei",
        "Microsoft YaHei UI",
        "Segoe UI",
        "SimSun",
        "NSimSun",
        "SimHei",
        "KaiTi",
        "FangSong",
        "Consolas",
        "Calibri",
        "Cambria",
        "MS Gothic",
        "MS Mincho",
        "Yu Gothic",
        "Malgun Gothic",
        "MingLiU",
        "PMingLiU",
        "Source Han Serif SC",
        "Source Han Sans SC",
        nullptr,
    };
    if (!name) {
        return false;
    }
    for (int i = 0; aliases[i]; i++) {
        if (str::EqI(name, aliases[i])) {
            return true;
        }
    }
    return false;
}

} // namespace

void SetAppDataDir(const char* dir) {
    str::ReplaceWithCopy(&gAppDataDir, dir);
}

bool IsRunningInPortableMode() {
    return false;
}

TempStr GetAppDataDirTemp() {
    if (gAppDataDir) {
        return str::DupTemp(gAppDataDir);
    }
    TempStr dir = GetSpecialFolderTemp(CSIDL_LOCAL_APPDATA, true);
    dir = path::JoinTemp(dir, kAppDataDirName);
    dir::CreateAll(dir);
    SetAppDataDir(dir);
    return gAppDataDir;
}

TempStr GetPathInAppDataDirTemp(const char* name) {
    if (!name) {
        return nullptr;
    }
    TempStr dir = GetAppDataDirTemp();
    return path::JoinTemp(dir, name);
}

TempStr MacSettingsPathTemp() {
    const char* overridePath = getenv("SUMATRA_SETTINGS_PATH");
    if (overridePath && overridePath[0]) {
        return str::DupTemp(overridePath);
    }
    return GetPathInAppDataDirTemp("SumatraPDF-settings.txt");
}

bool MacWriteFileAtomic(const char* path, const void* data, size_t len) {
    if (!path || !path[0]) {
        return false;
    }
    TempStr tmpPath = str::FormatTemp("%s.tmp.%d", path, (int)getpid());
    FILE* fp = fopen(tmpPath, "wb");
    if (!fp) {
        return false;
    }
    bool ok = len == 0 || fwrite(data, 1, len, fp) == len;
    if (fclose(fp) != 0) {
        ok = false;
    }
    if (!ok) {
        remove(tmpPath);
        return false;
    }
    if (rename(tmpPath, path) != 0) {
        remove(tmpPath);
        return false;
    }
    return true;
}

TempStr MacResolveFontNameTemp(const char* name) {
    if (!name || !name[0] || str::EqI(name, "automatic")) {
        return str::DupTemp(kDefaultUiFont);
    }
    if (IsAliasedUiFont(name)) {
        if (str::EqI(name, "SimSun") || str::EqI(name, "NSimSun") || str::EqI(name, "FangSong") ||
            str::EqI(name, "Source Han Serif SC")) {
            return str::DupTemp("Songti SC");
        }
        if (str::EqI(name, "Consolas")) {
            return str::DupTemp("Menlo");
        }
        if (str::EqI(name, "Calibri") || str::EqI(name, "Segoe UI")) {
            return str::DupTemp("Helvetica Neue");
        }
        if (str::EqI(name, "Cambria")) {
            return str::DupTemp("Times");
        }
        return str::DupTemp(kDefaultUiFont);
    }
    if (MacShimHasFontFamily(name)) {
        return str::DupTemp(name);
    }
    return str::DupTemp(kDefaultUiFont);
}

void MacNormalizeLoadedSettings(GlobalPrefs* prefs) {
    if (!prefs) {
        return;
    }
    NormalizeWindowRect(prefs->windowPos, 960, 720);
    NormalizeWindowRect(prefs->searchUIWindowPos, 420, 360);
    str::ReplaceWithCopy(&prefs->uiLanguage, "zh-CN");
    if (prefs->treeFontName) {
        TempStr resolved = MacResolveFontNameTemp(prefs->treeFontName);
        (void)resolved;
    }
}

void MacPrepareSettingsForSave(GlobalPrefs* prefs) {
    if (!prefs) {
        return;
    }
    NormalizeWindowRect(prefs->windowPos, 960, 720);
    NormalizeWindowRect(prefs->searchUIWindowPos, 420, 360);
    str::ReplaceWithCopy(&prefs->uiLanguage, "zh-CN");
}
