/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

enum class UpdateCheck {
    UserInitiated, // user used menu "Check update"
    Automatic,     // an automatic, periodic check done at startup
};

bool StartAsyncUpdateCheck(MainWindow* win, UpdateCheck updateCheckType);
void StartAutomaticUpdateChecks();
void RefreshAutomaticUpdateChecks();
bool StartInstallerAutoUpgrade(const char* installerPath);
bool UpdateSelfTo(const char* path);
bool UpdateInstalledExeFromSelf();
