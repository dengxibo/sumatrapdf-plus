/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "utils/LzmaSimpleArchive.h"
#include <shlobj.h>

#include "RegistryPreview.h"
#include "resource.h"

#include "utils/Log.h"

#define kThumbnailProviderClsid "{e357fccd-a995-4576-b01f-234630154e96}"
#define kExtractImageClsid "{bb2e617c-0920-11d1-9a0b-00c04fc2d6c1}"
#define kPreviewHandlerClsid "{8895b1c6-b41f-4c1c-a562-0d564250836f}"
#define kAppIdPrevHostExe "{6d2b5079-2f0b-48dd-ab7f-97cec514d30b}"
#define kAppIdPrevHostExeWow64 "{534a1e02-d58f-44f0-b58b-36cbed287c7c}"

#define kRegKeyPreviewHandlers "Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers"

// clang-format off
static struct {
    const char* clsid = nullptr;
    const char *ext = nullptr, *ext2 = nullptr;
    bool skip = false;
} gPreviewers[] = {
    {kPdfPreviewClsid, ".pdf"},
    {kCbxPreviewClsid, ".cbz", ".cbr"},
    {kCbxPreviewClsid, ".cb7", ".cbt"},
    {kTgaPreviewClsid, ".tga"},
    {kDjVuPreviewClsid, ".djvu"},
    {kXpsPreviewClsid, ".xps", ".oxps"},
    {kEpubPreviewClsid, ".epub"},
    {kFb2PreviewClsid, ".fb2", ".fb2z"},
    {kMobiPreviewClsid, ".mobi"},
};
// clang-format on

bool InstallPreviewDll(const char* dllPath, bool allUsers, int flags, const char* onlyExt) {
    HKEY hkey = allUsers ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    bool ok;
    bool installThumbnails = (flags & kPreviewInstallThumbnails) != 0;
    bool installHandlers = (flags & kPreviewInstallHandlers) != 0;
    if (!installThumbnails && !installHandlers) {
        return true;
    }

    for (auto& prev : gPreviewers) {
        if (prev.skip) {
            continue;
        }
        if (onlyExt && !str::EqI(prev.ext, onlyExt) && !(prev.ext2 && str::EqI(prev.ext2, onlyExt))) {
            continue;
        }
        const char* clsid = prev.clsid;
        const char* ext = onlyExt ? onlyExt : prev.ext;
        const char* ext2 = onlyExt ? nullptr : prev.ext2;
        ok = true;

        TempStr displayName = str::FormatTemp("SumatraPDF Preview (*%s)", ext);
        // register class
        TempStr key = str::FormatTemp("Software\\Classes\\CLSID\\%s", clsid);
        ok &= LoggedWriteRegStr(hkey, key, nullptr, displayName);
        ok &= LoggedWriteRegStr(hkey, key, "AppId", IsRunningInWow64() ? kAppIdPrevHostExeWow64 : kAppIdPrevHostExe);
        ok &= LoggedWriteRegStr(hkey, key, "DisplayName", displayName);
        key = str::FormatTemp("Software\\Classes\\CLSID\\%s\\InProcServer32", clsid);
        ok &= LoggedWriteRegStr(hkey, key, nullptr, dllPath);
        ok &= LoggedWriteRegStr(hkey, key, "ThreadingModel", "Apartment");
        if (installThumbnails) {
            // IThumbnailProvider
            key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kThumbnailProviderClsid, ext);
            ok &= LoggedWriteRegStr(hkey, key, nullptr, clsid);
            if (ext2) {
                key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kThumbnailProviderClsid, ext2);
                ok &= LoggedWriteRegStr(hkey, key, nullptr, clsid);
            }
        }
        if (installHandlers) {
            // IPreviewHandler
            key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kPreviewHandlerClsid, ext);
            ok &= LoggedWriteRegStr(hkey, key, nullptr, clsid);
            if (ext2) {
                key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kPreviewHandlerClsid, ext2);
                ok &= LoggedWriteRegStr(hkey, key, nullptr, clsid);
            }
            ok &= LoggedWriteRegStr(hkey, kRegKeyPreviewHandlers, clsid, displayName);
        }
        if (!ok) {
            return false;
        }
    }

    return true;
}

static void DeleteOrFail(const char* key, HRESULT* hr) {
    LoggedDeleteRegKey(HKEY_LOCAL_MACHINE, key);
    if (!LoggedDeleteRegKey(HKEY_CURRENT_USER, key)) {
        *hr = E_FAIL;
    }
}

// we delete from HKLM and HKCU for compat with pre-3.4
bool UninstallPreviewDll() {
    HRESULT hr = S_OK;

    TempStr key;
    for (auto& prev : gPreviewers) {
        if (prev.skip) {
            logf("UninstallPreviewDll: skipping '%s'\n", prev.ext);
            continue;
        }
        const char* clsid = prev.clsid;
        const char* ext = prev.ext;
        const char* ext2 = prev.ext2;

        // unregister preview handler
        DeleteRegValue(HKEY_LOCAL_MACHINE, kRegKeyPreviewHandlers, clsid);
        DeleteRegValue(HKEY_CURRENT_USER, kRegKeyPreviewHandlers, clsid);
        // remove class data
        key = str::FormatTemp("Software\\Classes\\CLSID\\%s", clsid);
        DeleteOrFail(key, &hr);
        // IThumbnailProvider
        key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kThumbnailProviderClsid, ext);
        DeleteOrFail(key, &hr);
        if (ext2) {
            key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kThumbnailProviderClsid, ext2);
            DeleteOrFail(key, &hr);
        }
        // IExtractImage (for Windows XP)
        key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kExtractImageClsid, ext);
        DeleteOrFail(key, &hr);
        if (ext2) {
            key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kExtractImageClsid, ext2);
            DeleteOrFail(key, &hr);
        }
        // IPreviewHandler
        key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kPreviewHandlerClsid, ext);
        DeleteOrFail(key, &hr);
        if (ext2) {
            key = str::FormatTemp("Software\\Classes\\%s\\shellex\\" kPreviewHandlerClsid, ext2);
            DeleteOrFail(key, &hr);
        }
        logf("UninstallPreviewDll: removed '%s'\n", prev.ext);
    }
    return hr == S_OK ? true : false;
}

// TODO: is anyone using this functionality?
void DisablePreviewInstallExts(const char* cmdLine) {
    // allows installing only a subset of available preview handlers
    if (str::StartsWithI(cmdLine, "exts:")) {
        TempStr extsList = str::DupTemp(cmdLine + 5);
        str::ToLowerInPlace(extsList);
        str::TransCharsInPlace(extsList, ";. :", ",,,\0");
        StrVec exts;
        Split(&exts, extsList, ",", true);
        for (auto& p : gPreviewers) {
            p.skip = !exts.Contains(p.ext + 1);
        }
    }
}

bool IsPreviewInstalled() {
    const char* key = ".pdf\\shellex\\{8895b1c6-b41f-4c1c-a562-0d564250836f}";
    char* iid = LoggedReadRegStrTemp(HKEY_CLASSES_ROOT, key, nullptr);
    bool isInstalled = str::EqI(iid, kPdfPreviewClsid);
    logf("IsPreviewInstalled() isInstalled=%d\n", (int)isInstalled);
    return isInstalled;
}

bool PreviewDllAvailableBesideExe() {
    TempStr dir = GetSelfExeDirTemp();
    if (!dir) {
        return false;
    }
    TempStr dllPath = path::JoinTemp(dir, "PdfPreview.dll");
    TempStr mupdfPath = path::JoinTemp(dir, "libmupdf.dll");
    return dllPath && mupdfPath && file::Exists(dllPath) && file::Exists(mupdfPath);
}

static bool PreviewServerDllExists(const char* clsid) {
    if (str::IsEmpty(clsid)) {
        return false;
    }
    // HKEY_CLASSES_ROOT is already the merged Software\Classes view.
    TempStr key = str::FormatTemp("CLSID\\%s\\InProcServer32", clsid);
    char* path = LoggedReadRegStrTemp(HKEY_CLASSES_ROOT, key, nullptr);
    return path && file::Exists(path);
}

static bool ShellHandlerMissingOrBroken(const char* ext, const char* shellClsid) {
    TempStr key = str::FormatTemp("%s\\shellex\\%s", ext, shellClsid);
    char* iid = LoggedReadRegStrTemp(HKEY_CLASSES_ROOT, key, nullptr);
    if (str::IsEmpty(iid)) {
        return true;
    }
    return !PreviewServerDllExists(iid);
}

static bool OurPreviewServerNeedsPathUpdate(const char* clsid, const char* dllPath) {
    TempStr key = str::FormatTemp("CLSID\\%s\\InProcServer32", clsid);
    char* path = LoggedReadRegStrTemp(HKEY_CLASSES_ROOT, key, nullptr);
    return str::IsEmpty(path) || !str::EqI(path, dllPath) || !file::Exists(path);
}

static bool HandlerIsOursAndStale(const char* ext, const char* shellClsid, const char* ourClsid, const char* dllPath) {
    TempStr key = str::FormatTemp("%s\\shellex\\%s", ext, shellClsid);
    char* iid = LoggedReadRegStrTemp(HKEY_CLASSES_ROOT, key, nullptr);
    return str::EqI(iid, ourClsid) && OurPreviewServerNeedsPathUpdate(ourClsid, dllPath);
}

static bool EnsurePortableExplorerPreviewExt(const char* ext, const char* clsid, const char* dllPath) {
    bool needThumb = ShellHandlerMissingOrBroken(ext, kThumbnailProviderClsid);
    bool needPreview = ShellHandlerMissingOrBroken(ext, kPreviewHandlerClsid);
    bool refreshThumb = !needThumb && HandlerIsOursAndStale(ext, kThumbnailProviderClsid, clsid, dllPath);
    bool refreshPreview = !needPreview && HandlerIsOursAndStale(ext, kPreviewHandlerClsid, clsid, dllPath);
    if (!needThumb && !needPreview && !refreshThumb && !refreshPreview) {
        return false;
    }

    int flags = 0;
    if (needThumb || refreshThumb) {
        flags |= kPreviewInstallThumbnails;
    }
    if (needPreview || refreshPreview) {
        flags |= kPreviewInstallHandlers;
    }
    if (flags == 0) {
        return false;
    }
    logf("EnsurePortableExplorerPreviewExt() ext='%s' flags=%d dll='%s'\n", ext, flags, dllPath);
    return InstallPreviewDll(dllPath, false, flags, ext);
}

static bool WriteEmbeddedPreviewFile(const char* destPath, const u8* data, size_t size) {
    if (file::Exists(destPath) && file::GetSize(destPath) == (i64)size) {
        return true;
    }
    ByteSlice slice((u8*)data, size);
    if (file::WriteFile(destPath, slice)) {
        return true;
    }
    // Explorer may still have the previous DLL loaded. Keep it if it is usable.
    return file::Exists(destPath);
}

// The portable EXE carries PdfPreview.dll and libmupdf.dll so an EXE-only
// upgrade can restore Explorer thumbnails.
void ExtractEmbeddedPreviewDlls() {
    LoadedDataResource res{};
    if (!LockDataResource(IDR_PREVIEW_PAK, &res) || !res.data || res.dataSize <= 0) {
        return;
    }
    lzma::SimpleArchive archive{};
    if (!lzma::ParseSimpleArchive(res.data, (size_t)res.dataSize, &archive)) {
        log("ExtractEmbeddedPreviewDlls: preview payload is corrupt\n");
        return;
    }
    TempStr dir = GetSelfExeDirTemp();
    if (!dir) {
        return;
    }
    for (int i = 0; i < archive.filesCount; i++) {
        lzma::FileInfo* fi = &archive.files[i];
        if (!fi->name || (!str::EqI(fi->name, "PdfPreview.dll") && !str::EqI(fi->name, "libmupdf.dll"))) {
            continue;
        }
        u8* data = lzma::GetFileDataByIdx(&archive, i, nullptr);
        if (!data) {
            logf("ExtractEmbeddedPreviewDlls: failed to unpack '%s'\n", fi->name);
            continue;
        }
        TempStr destPath = path::JoinTemp(dir, fi->name);
        if (!WriteEmbeddedPreviewFile(destPath, data, fi->uncompressedSize)) {
            logf("ExtractEmbeddedPreviewDlls: failed to write '%s'\n", destPath);
        }
        free(data);
    }
}

// Portable Plus ships PdfPreview.dll beside the exe. Explorer otherwise falls
// back to the file icon. Register a missing thumbnail or preview handler, and
// leave a working handler from another program in place.
void EnsurePortableExplorerPdfPreviews() {
    ExtractEmbeddedPreviewDlls();
    if (!PreviewDllAvailableBesideExe()) {
        return;
    }
    TempStr dir = GetSelfExeDirTemp();
    TempStr dllPath = path::JoinTemp(dir, "PdfPreview.dll");
    bool changed = false;
    for (auto& prev : gPreviewers) {
        if (EnsurePortableExplorerPreviewExt(prev.ext, prev.clsid, dllPath)) {
            changed = true;
        }
        if (prev.ext2 && EnsurePortableExplorerPreviewExt(prev.ext2, prev.clsid, dllPath)) {
            changed = true;
        }
    }
    if (changed) {
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }
}
