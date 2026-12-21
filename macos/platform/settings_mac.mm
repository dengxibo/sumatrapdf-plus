#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/WinUtil.h"
#include "AppTools.h"
#include "settings_mac.h"

namespace {

constexpr const char* kAppDataDirName = "SumatraPDF Plus";
char* gAppDataDir = nullptr;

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
    return GetPathInAppDataDirTemp("SumatraPDF-settings.txt");
}
